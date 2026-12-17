// "Clawd Rain" — see trip_game.h.
//
// Rendering: only what moved is repainted. Every frame collects dirty
// rectangles (old ∪ new position of each thing that moved, shield craters,
// and whatever LVGL flushed over the play field), then trip_pix repaints each
// one in bands through the splash strip buffer, compositing everything that
// overlaps it. No frame buffer: the game's whole RAM is one ~0.5 KB struct on
// the heap, freed when the page is left without a game in progress.
//
// Runs on the loop task at 30 fps; nothing here blocks (no delays, no I/O
// except an NVS write on pause / game over), so the net and voice tasks and
// LVGL keep their time.

#include "trip_game.h"
#if TRIP_BUDDY

#include <Arduino.h>
#include <Preferences.h>
#include "trip_internal.h"
#include "trip_data.h"
#include "trip_logic.h"
#include "trip_pix.h"
#include "trip_sprites.h"
#include "chime.h"
#include "theme.h"

#define GW        480
#define GAME_Y0   64                // HUD above (LVGL labels)
static const PixRect FIELD = {0, GAME_Y0, GW, 480 - GAME_Y0};

#define COLS      8
#define ROWS_N    4
#define INV_S     2
#define INV_W     (15 * INV_S)
#define INV_H     (13 * INV_S)
#define COLP      44
#define ROWP      36
#define STEP_X    6
#define DROP_Y    14
#define FORM_Y    112
#define LANE_Y    72                // golden Clawd lane
#define SH_N      3
#define SH_CW     32                // shield cells (2 px each)
#define SH_CH     20
#define SH_PX     2
#define SH_Y      350
#define SHIP_Y    440
#define SHIP_W    30
#define SHIP_H    20
#define SHOT_W    4
#define SHOT_H    12
#define SHOT_V    14
#define N_SHOTS   2
#define N_BOMBS   5
#define BOMB_W    10
#define BOMB_H    12
#define N_POPS    6
#define POP_W     18
#define POP_H     14
#define FRAME_MS  33
#define FIRE_EVERY 15               // auto-fire: one shot per 0.5 s
#define DEAD_FRAMES 45

static const int SH_X[SH_N] = {100 - 32, 240 - 32, 380 - 32};
static const uint16_t ROW_PAL[ROWS_N][10] = {
    {0, 0xEC8C, 0x0861}, {0, 0xDBAA, 0x0861}, {0, 0xDBAA, 0x0861}, {0, 0xC309, 0x0861}};
static const int ROW_POINTS[ROWS_N] = {40, 30, 20, 10};

enum GState { G_READY, G_RUN, G_PAUSED, G_WAVE, G_OVER };

struct Obj { int16_t x, y; bool on; };
struct Pop { int16_t x, y; uint8_t t; };

struct Game {
    GState   st;
    uint32_t frame, last_ms, wave_ms;
    int16_t  fx, fy, dir;
    uint8_t  anim;
    uint8_t  alive[ROWS_N];          // bit c = column c
    int16_t  step_cd;
    int16_t  ship_x, target_x;
    int16_t  dead_t;
    uint8_t  lives, wave;
    int16_t  fire_cd;
    Obj      shots[N_SHOTS], bombs[N_BOMBS], bonus;
    int8_t   bonus_dir;
    int16_t  bonus_value;
    uint32_t bonus_next;
    Pop      pops[N_POPS];
    uint32_t shield[SH_N][SH_CH];    // bit x = cell alive
    uint32_t score, hi;
    bool     hi_dirty, mute, need_full;
};

static Game* g = nullptr;
static bool  shown = false;

// HUD
static lv_obj_t *h_score, *h_hi, *h_lives, *h_mute, *card, *card_title, *card_sub;

// ---- Dirty rectangles ----
#define N_DIRTY 40
static PixRect dirty[N_DIRTY];
static int     n_dirty = 0;

static void add_dirty(PixRect r) {
    if (pix_empty(r)) return;
    for (int i = 0; i < n_dirty; i++)
        if (pix_overlap(dirty[i], r)) { dirty[i] = pix_union(dirty[i], r); return; }
    if (n_dirty < N_DIRTY) dirty[n_dirty++] = r;
    else dirty[N_DIRTY - 1] = pix_union(dirty[N_DIRTY - 1], r);
}

static inline PixRect rect(int x, int y, int w, int h) { return PixRect{(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h}; }

// ---- Bento shields ----
static uint16_t bento_color(int cx, int cy) {
    const uint16_t LACQUER = 0x90A2, RICE = 0xF79E, SESAME = 0x2104, SALMON = 0xFC0E,
                   STRIPE = 0xFE59, EDAMAME = 0x4E66, EGG = 0xFE6A;
    if (cx < 1 || cx > SH_CW - 2 || cy < 1 || cy > SH_CH - 2) return LACQUER;
    if (cx == 15 || cx == 16) return LACQUER;
    if (cx < 15) return ((cx * 7 + cy * 13) % 23 == 0) ? SESAME : RICE;
    if (cy == 9 || cy == 10) return LACQUER;
    if (cy < 9) return ((cx + cy) % 4 == 0) ? STRIPE : SALMON;
    return cx < 24 ? EDAMAME : EGG;
}

static void shields_reset(void) {
    for (int s = 0; s < SH_N; s++)
        for (int y = 0; y < SH_CH; y++) {
            uint32_t row = 0xFFFFFFFFu;
            // Rounded top corners.
            if (y == 0) row &= ~(0x3u | (0x3u << 30));
            if (y == 1) row &= ~(0x1u | (0x1u << 31));
            g->shield[s][y] = row;
        }
}

// Knock a ragged hole around cell (cx, cy) of shield s.
static void crater(int s, int cx, int cy) {
    int x1 = 99, y1 = 99, x2 = -1, y2 = -1;
    for (int dy = -2; dy <= 2; dy++)
        for (int dx = -2; dx <= 2; dx++) {
            const int x = cx + dx, y = cy + dy;
            if (x < 0 || x >= SH_CW || y < 0 || y >= SH_CH) continue;
            const int d = (dx < 0 ? -dx : dx) + (dy < 0 ? -dy : dy);
            if (d > 2 && (pix_rand() & 1)) continue;
            g->shield[s][y] &= ~(1u << x);
            if (x < x1) x1 = x;
            if (y < y1) y1 = y;
            if (x > x2) x2 = x;
            if (y > y2) y2 = y;
        }
    if (x2 >= 0) add_dirty(rect(SH_X[s] + x1 * SH_PX, SH_Y + y1 * SH_PX, (x2 - x1 + 1) * SH_PX, (y2 - y1 + 1) * SH_PX));
}

// First live shield cell on the column x between pixel rows y_from..y_to,
// scanning in that direction. True (and a crater) on a hit.
static bool shield_hit(int x, int y_from, int y_to) {
    for (int s = 0; s < SH_N; s++) {
        if (x < SH_X[s] || x >= SH_X[s] + SH_CW * SH_PX) continue;
        const int cx = (x - SH_X[s]) / SH_PX;
        const int step = y_to >= y_from ? 1 : -1;
        for (int y = y_from; ; y += step) {
            if (y >= SH_Y && y < SH_Y + SH_CH * SH_PX) {
                const int cy = (y - SH_Y) / SH_PX;
                if (g->shield[s][cy] & (1u << cx)) { crater(s, cx, cy); return true; }
            }
            if (y == y_to) break;
        }
    }
    return false;
}

// Clawds marching through a shield eat it.
static void shields_eat(const PixRect& r) {
    for (int s = 0; s < SH_N; s++) {
        const PixRect sr = rect(SH_X[s], SH_Y, SH_CW * SH_PX, SH_CH * SH_PX);
        if (!pix_overlap(sr, r)) continue;
        for (int cy = 0; cy < SH_CH; cy++) {
            const int py = SH_Y + cy * SH_PX;
            if (py + SH_PX <= r.y || py >= r.y + r.h) continue;
            for (int cx = 0; cx < SH_CW; cx++) {
                const int px = SH_X[s] + cx * SH_PX;
                if (px + SH_PX <= r.x || px >= r.x + r.w) continue;
                g->shield[s][cy] &= ~(1u << cx);
            }
        }
        add_dirty(sr);
    }
}

// ---- Painting ----
static void paint(const PixBand& b, void*) {
    const PixRect band = rect(b.x, b.y, b.w, b.h);
    for (int s = 0; s < SH_N; s++) {
        if (!pix_overlap(band, rect(SH_X[s], SH_Y, SH_CW * SH_PX, SH_CH * SH_PX))) continue;
        for (int cy = 0; cy < SH_CH; cy++) {
            const int py = SH_Y + cy * SH_PX;
            if (py + SH_PX <= b.y || py >= b.y + b.h) continue;
            const uint32_t row = g->shield[s][cy];
            if (!row) continue;
            for (int cx = 0; cx < SH_CW; cx++)
                if (row & (1u << cx)) pix_fill(b, SH_X[s] + cx * SH_PX, py, SH_PX, SH_PX, bento_color(cx, cy));
        }
    }
    for (int r = 0; r < ROWS_N; r++) {
        if (!g->alive[r]) continue;
        const int y = g->fy + r * ROWP;
        if (y + INV_H <= b.y || y >= b.y + b.h) continue;
        for (int c = 0; c < COLS; c++)
            if (g->alive[r] & (1u << c))
                pix_blit(b, g->anim ? CLAWD_B : CLAWD_A, ROW_PAL[r], g->fx + c * COLP, y, INV_S);
    }
    if (g->bonus.on) pix_blit(b, g->anim ? CLAWD_B : CLAWD_A, GOLDEN_PAL, g->bonus.x, g->bonus.y, INV_S);
    for (int i = 0; i < N_POPS; i++)
        if (g->pops[i].t) pix_blit(b, BURST, BURST_PAL, g->pops[i].x, g->pops[i].y, 2);
    if (!g->dead_t && g->lives) pix_blit(b, SHIP, SHIP_PAL, g->ship_x, SHIP_Y, 2);
    for (int i = 0; i < N_SHOTS; i++)
        if (g->shots[i].on) pix_fill(b, g->shots[i].x, g->shots[i].y, SHOT_W, SHOT_H, 0xFFE0);
    for (int i = 0; i < N_BOMBS; i++)
        if (g->bombs[i].on) pix_blit(b, SUSHI, SUSHI_PAL, g->bombs[i].x, g->bombs[i].y, 2);
}

static void present(void) {
    if (g->need_full) { n_dirty = 0; add_dirty(FIELD); g->need_full = false; }
    for (int i = 0; i < n_dirty; i++)
        if (!pix_present(dirty[i], FIELD, paint, nullptr)) { g->need_full = true; break; }
    n_dirty = 0;
}

// ---- HUD / card ----
static void sound(chime_cue_t c) {
    if (g->mute) return;
    if (trip_clock_ok()) {                       // quiet hours where Rick is
        struct tm tm;
        #if HOME_EDITION
        trip_localtime(trip_now(), trip_here_posix(), &tm);
#else
        trip_localtime(trip_now(), g_trip.has_here ? g_trip.here.posix : "", &tm);
#endif
        if (trip_quiet_hour(tm.tm_hour)) return;
    }
    chime_play_cue(c);
}

static void hud(void) {
    lv_label_set_text_fmt(h_score, "%lu", (unsigned long)g->score);
    lv_label_set_text_fmt(h_hi, "HI %lu", (unsigned long)g->hi);
    lv_label_set_text_fmt(h_lives, "Ships %u", g->lives);
    lv_label_set_text(h_mute, g->mute ? "sound off" : "");
}

static void show_card(const char* title, const char* sub) {
    if (!title) { lv_obj_add_flag(card, LV_OBJ_FLAG_HIDDEN); return; }
    lv_label_set_text(card_title, title);
    lv_label_set_text(card_sub, sub);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_HIDDEN);
}

static void save_prefs(void) {
    Preferences p;
    p.begin("trip", false);
    if (g->hi_dirty) p.putULong("g_hi", g->hi);
    p.putBool("g_mute", g->mute);
    p.end();
    g->hi_dirty = false;
}

// ---- Game flow ----
static int step_interval(void) {
    int alive = 0;
    for (int r = 0; r < ROWS_N; r++) alive += __builtin_popcount(g->alive[r]);
    int iv = 2 + alive * 14 / (COLS * ROWS_N) - (g->wave > 1 ? (g->wave - 1 < 4 ? g->wave - 1 : 4) : 0) / 2;
    return iv < 1 ? 1 : iv;
}

static void new_wave(void) {
    for (int r = 0; r < ROWS_N; r++) g->alive[r] = (1u << COLS) - 1;
    g->fx = (GW - ((COLS - 1) * COLP + INV_W)) / 2;
    g->fy = FORM_Y + (g->wave > 1 ? ((g->wave - 1 < 3 ? g->wave - 1 : 3) * 12) : 0);
    g->dir = 1;
    g->anim = 0;
    g->step_cd = step_interval();
    for (int i = 0; i < N_SHOTS; i++) g->shots[i].on = false;
    for (int i = 0; i < N_BOMBS; i++) g->bombs[i].on = false;
    for (int i = 0; i < N_POPS; i++) g->pops[i].t = 0;
    g->bonus.on = false;
    g->bonus_next = g->frame + 600 + pix_rand() % 400;
    shields_reset();
    g->need_full = true;
}

static void new_game(void) {
    g->score = 0;
    g->lives = 3;
    g->wave = 1;
    g->frame = 0;
    g->ship_x = g->target_x = (GW - SHIP_W) / 2;
    g->dead_t = 0;
    g->fire_cd = FIRE_EVERY;
    new_wave();
    g->st = G_RUN;
    g->last_ms = millis();
    show_card(nullptr, nullptr);
    hud();
}

static void game_over(void) {
    g->st = G_OVER;
    if (g->hi_dirty) save_prefs();
    char sub[48];
    snprintf(sub, sizeof(sub), "Score %lu - tap to play again", (unsigned long)g->score);
    show_card("Game over", sub);
}

static void add_points(int pts) {
    g->score += pts;
    if (g->score > g->hi) { g->hi = g->score; g->hi_dirty = true; }
    hud();
}

static void pop_at(int x, int y) {
    for (int i = 0; i < N_POPS; i++)
        if (!g->pops[i].t) { g->pops[i] = Pop{(int16_t)x, (int16_t)y, 8}; add_dirty(rect(x, y, POP_W, POP_H)); return; }
}

static bool fire(void) {
    if (g->dead_t || !g->lives) return false;
    for (int i = 0; i < N_SHOTS; i++)
        if (!g->shots[i].on) {
            g->shots[i] = Obj{(int16_t)(g->ship_x + SHIP_W / 2 - SHOT_W / 2), (int16_t)(SHIP_Y - SHOT_H), true};
            g->fire_cd = FIRE_EVERY;
            return true;
        }
    return false;
}

static PixRect row_rect(int r, int fx, int fy) {
    int c1 = -1, c2 = -1;
    for (int c = 0; c < COLS; c++)
        if (g->alive[r] & (1u << c)) { if (c1 < 0) c1 = c; c2 = c; }
    if (c1 < 0) return rect(0, 0, 0, 0);
    return rect(fx + c1 * COLP, fy + r * ROWP, (c2 - c1) * COLP + INV_W, INV_H);
}

static void formation_step(void) {
    int c1 = COLS, c2 = -1;
    for (int r = 0; r < ROWS_N; r++)
        for (int c = 0; c < COLS; c++)
            if (g->alive[r] & (1u << c)) { if (c < c1) c1 = c; if (c > c2) c2 = c; }
    if (c2 < 0) return;
    const int ofx = g->fx, ofy = g->fy;
    const int left = g->fx + c1 * COLP + g->dir * STEP_X, right = g->fx + c2 * COLP + INV_W + g->dir * STEP_X;
    if (left < 8 || right > GW - 8) { g->fy += DROP_Y; g->dir = -g->dir; }
    else                            g->fx += g->dir * STEP_X;
    g->anim ^= 1;
    int bottom = 0;
    for (int r = 0; r < ROWS_N; r++) {
        if (!g->alive[r]) continue;
        const PixRect nr = row_rect(r, g->fx, g->fy);
        add_dirty(pix_union(row_rect(r, ofx, ofy), nr));
        if (nr.y + nr.h >= SH_Y) {
            for (int c = 0; c < COLS; c++)
                if (g->alive[r] & (1u << c)) shields_eat(rect(g->fx + c * COLP, nr.y, INV_W, INV_H));
        }
        bottom = nr.y + nr.h;
    }
    g->step_cd = step_interval();
    if (bottom >= SHIP_Y) {                      // they landed
        g->lives = 0;
        hud();
        sound(CHIME_CUE_GAME_LOSE);
        game_over();
    }
}

static void lose_ship(void) {
    pop_at(g->ship_x + 6, SHIP_Y + 3);
    add_dirty(rect(g->ship_x, SHIP_Y, SHIP_W, SHIP_H));
    g->dead_t = DEAD_FRAMES;
    if (g->lives) g->lives--;
    for (int i = 0; i < N_BOMBS; i++)
        if (g->bombs[i].on) { add_dirty(rect(g->bombs[i].x, g->bombs[i].y, BOMB_W, BOMB_H)); g->bombs[i].on = false; }
    sound(CHIME_CUE_GAME_LOSE);
    hud();
}

static void step(void) {
    g->frame++;

    // Ship follows the finger, at most 16 px a frame.
    if (!g->dead_t) {
        int dx = g->target_x - g->ship_x;
        if (dx > 16) dx = 16;
        if (dx < -16) dx = -16;
        if (dx) {
            const int nx = LV_CLAMP(4, g->ship_x + dx, GW - SHIP_W - 4);
            add_dirty(pix_union(rect(g->ship_x, SHIP_Y, SHIP_W, SHIP_H), rect(nx, SHIP_Y, SHIP_W, SHIP_H)));
            g->ship_x = nx;
        }
        if (--g->fire_cd <= 0) { fire(); if (g->fire_cd <= 0) g->fire_cd = 4; }
    } else if (--g->dead_t == 0) {
        if (!g->lives) { game_over(); return; }
        g->ship_x = g->target_x = (GW - SHIP_W) / 2;
        add_dirty(rect(g->ship_x, SHIP_Y, SHIP_W, SHIP_H));
    }

    // Shots.
    for (int i = 0; i < N_SHOTS; i++) {
        Obj& s = g->shots[i];
        if (!s.on) continue;
        const PixRect old = rect(s.x, s.y, SHOT_W, SHOT_H);
        const int oy = s.y;
        s.y -= SHOT_V;
        bool gone = s.y < GAME_Y0;
        if (!gone && shield_hit(s.x + SHOT_W / 2, oy, s.y)) gone = true;
        const PixRect sr = rect(s.x, s.y, SHOT_W, SHOT_H + SHOT_V);   // swept
        for (int r = 0; r < ROWS_N && !gone; r++)
            for (int c = 0; c < COLS && !gone; c++) {
                if (!(g->alive[r] & (1u << c))) continue;
                const PixRect ir = rect(g->fx + c * COLP, g->fy + r * ROWP, INV_W, INV_H);
                if (!pix_overlap(sr, ir)) continue;
                g->alive[r] &= ~(1u << c);
                add_dirty(ir);
                pop_at(ir.x + 6, ir.y + 6);
                add_points(ROW_POINTS[r]);
                sound(CHIME_CUE_GAME_HIT);
                gone = true;
            }
        if (!gone && g->bonus.on && pix_overlap(sr, rect(g->bonus.x, g->bonus.y, INV_W, INV_H))) {
            add_dirty(rect(g->bonus.x, g->bonus.y, INV_W, INV_H));
            pop_at(g->bonus.x + 6, g->bonus.y + 6);
            g->bonus.on = false;
            add_points(g->bonus_value);
            sound(CHIME_CUE_GAME_BONUS);
            gone = true;
        }
        if (gone) { s.on = false; add_dirty(old); }
        else      add_dirty(pix_union(old, rect(s.x, s.y, SHOT_W, SHOT_H)));
    }

    // Wave cleared?
    bool any = false;
    for (int r = 0; r < ROWS_N; r++) any |= g->alive[r] != 0;
    if (!any) {
        g->wave++;
        g->st = G_WAVE;
        g->wave_ms = millis();
        char t[16];
        snprintf(t, sizeof(t), "Wave %u", g->wave);
        show_card(t, "They're faster now");
        return;
    }

    // March.
    if (--g->step_cd <= 0) {
        formation_step();
        if (g->st != G_RUN) return;
    }

    // Sushi.
    const int wv = g->wave < 6 ? g->wave : 6;
    const int max_bombs = 2 + (wv < 3 ? wv : 3);
    int nb = 0;
    for (int i = 0; i < N_BOMBS; i++) nb += g->bombs[i].on;
    if (nb < max_bombs && !g->dead_t && pix_rand() % (uint32_t)(45 - 5 * wv) == 0) {
        const int c = (int)(pix_rand() % COLS);
        for (int r = ROWS_N - 1; r >= 0; r--)
            if (g->alive[r] & (1u << c)) {
                for (int i = 0; i < N_BOMBS; i++)
                    if (!g->bombs[i].on) {
                        g->bombs[i] = Obj{(int16_t)(g->fx + c * COLP + INV_W / 2 - BOMB_W / 2),
                                          (int16_t)(g->fy + r * ROWP + INV_H), true};
                        break;
                    }
                break;
            }
    }
    const int bv = 4 + wv / 2;
    const PixRect ship = rect(g->ship_x + 3, SHIP_Y + 3, SHIP_W - 6, SHIP_H - 3);
    for (int i = 0; i < N_BOMBS; i++) {
        Obj& b = g->bombs[i];
        if (!b.on) continue;
        const PixRect old = rect(b.x, b.y, BOMB_W, BOMB_H);
        const int oy = b.y;
        b.y += bv;
        bool gone = b.y >= 480;
        if (!gone && shield_hit(b.x + BOMB_W / 2, oy + BOMB_H, b.y + BOMB_H)) gone = true;
        if (!gone && !g->dead_t && pix_overlap(rect(b.x, b.y, BOMB_W, BOMB_H), ship)) {
            gone = true;
            b.on = false;
            add_dirty(old);
            lose_ship();
            continue;
        }
        if (gone) { b.on = false; add_dirty(old); }
        else      add_dirty(pix_union(old, rect(b.x, b.y, BOMB_W, BOMB_H)));
    }

    // Golden Clawd.
    if (!g->bonus.on && g->frame >= g->bonus_next) {
        g->bonus_dir = (pix_rand() & 1) ? 1 : -1;
        g->bonus = Obj{(int16_t)(g->bonus_dir > 0 ? -INV_W : GW), LANE_Y, true};
        g->bonus_value = 50 * pix_rand_range(1, 6);
    }
    if (g->bonus.on) {
        const PixRect old = rect(g->bonus.x, g->bonus.y, INV_W, INV_H);
        g->bonus.x += 3 * g->bonus_dir;
        if (g->bonus.x < -INV_W || g->bonus.x > GW) {
            g->bonus.on = false;
            g->bonus_next = g->frame + 600 + pix_rand() % 450;
            add_dirty(old);
        } else {
            add_dirty(pix_union(old, rect(g->bonus.x, g->bonus.y, INV_W, INV_H)));
        }
    }

    // Pops fade.
    for (int i = 0; i < N_POPS; i++)
        if (g->pops[i].t && --g->pops[i].t == 0) add_dirty(rect(g->pops[i].x, g->pops[i].y, POP_W, POP_H));
}

// ---- Public ----

void trip_game_build(lv_obj_t* page, const lv_font_t* small, const lv_font_t* body, const lv_font_t* title) {
    // Score: tap toggles the sound.
    lv_obj_t* sb = lv_obj_create(page);
    lv_obj_set_pos(sb, 0, 0);
    lv_obj_set_size(sb, 170, GAME_Y0);
    lv_obj_set_style_bg_opa(sb, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(sb, 0, 0);
    lv_obj_set_style_pad_all(sb, 0, 0);
    lv_obj_clear_flag(sb, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(sb, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_set_user_data(sb, (void*)(intptr_t)TRIP_GAME_ACT_MUTE);
    h_score = lv_label_create(sb);
    lv_obj_set_style_text_font(h_score, body, 0);
    lv_obj_set_style_text_color(h_score, THEME_TEXT, 0);
    lv_obj_set_pos(h_score, 24, 8);
    lv_label_set_text(h_score, "0");
    h_mute = lv_label_create(sb);
    lv_obj_set_style_text_font(h_mute, small, 0);
    lv_obj_set_style_text_color(h_mute, THEME_DIM, 0);
    lv_obj_set_pos(h_mute, 24, 36);
    lv_label_set_text(h_mute, "");
    h_hi = lv_label_create(page);
    lv_obj_set_style_text_font(h_hi, small, 0);
    lv_obj_set_style_text_color(h_hi, THEME_DIM, 0);
    lv_obj_align(h_hi, LV_ALIGN_TOP_MID, -20, 14);
    lv_label_set_text(h_hi, "");
    h_lives = lv_label_create(page);
    lv_obj_set_style_text_font(h_lives, small, 0);
    lv_obj_set_style_text_color(h_lives, THEME_TEXT, 0);
    lv_obj_align(h_lives, LV_ALIGN_TOP_RIGHT, -24, 14);   // the battery icon is hidden here
    lv_label_set_text(h_lives, "");

    card = lv_obj_create(page);
    lv_obj_set_size(card, 360, 124);
    lv_obj_align(card, LV_ALIGN_TOP_MID, 0, 196);
    lv_obj_set_style_bg_color(card, THEME_PANEL, 0);
    lv_obj_set_style_bg_opa(card, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(card, 0, 0);
    lv_obj_set_style_radius(card, 12, 0);
    lv_obj_set_style_pad_all(card, 0, 0);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(card, LV_OBJ_FLAG_EVENT_BUBBLE);
    card_title = lv_label_create(card);
    lv_obj_set_style_text_font(card_title, title, 0);
    lv_obj_set_style_text_color(card_title, THEME_ACCENT, 0);
    lv_obj_align(card_title, LV_ALIGN_TOP_MID, 0, 22);
    card_sub = lv_label_create(card);
    lv_obj_set_style_text_font(card_sub, small, 0);
    lv_obj_set_style_text_color(card_sub, THEME_TEXT, 0);
    lv_obj_set_width(card_sub, 340);
    lv_obj_set_style_text_align(card_sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(card_sub, LV_ALIGN_TOP_MID, 0, 72);
    lv_label_set_text(card_sub, "");
}

void trip_game_show(void) {
    shown = true;
    if (!g) {
        g = (Game*)calloc(1, sizeof(Game));
        if (!g) { show_card("Not enough memory", "Try again later"); return; }
        Preferences p;
        p.begin("trip", true);
        g->hi = p.getULong("g_hi", 0);
        g->mute = p.getBool("g_mute", false);
        p.end();
        g->lives = 3;
        g->st = G_READY;
        new_wave();                              // something to look at behind the card
    }
    g->need_full = true;
    n_dirty = 0;
    PixRect r;
    pix_take_flushed(&r);                        // stale; the page's first pass repaints all
    hud();
    if (g->st == G_READY)       show_card("Clawd Rain", "Drag to move - it fires by itself - tap to start");
    else if (g->st == G_PAUSED) show_card("Paused", "Tap to carry on");
    else if (g->st == G_OVER)   game_over();
}

void trip_game_hide(void) {
    shown = false;
    if (!g) return;
    if (g->st == G_RUN || g->st == G_WAVE) g->st = G_PAUSED;
    if (g->hi_dirty) save_prefs();
    if (g->st == G_READY || g->st == G_OVER) { free(g); g = nullptr; }   // nothing to come back to
}

void trip_game_pause(void) {
    if (!g || !(g->st == G_RUN || g->st == G_WAVE)) return;
    g->st = G_PAUSED;
    show_card("Paused", "Tap to carry on");
}

bool trip_game_running(void) { return g && shown && (g->st == G_RUN || g->st == G_WAVE); }

void trip_game_touch(lv_event_code_t code, int act, int x, int y) {
    (void)y;
    if (!g) return;
    if (code == LV_EVENT_PRESSED && act == TRIP_GAME_ACT_MUTE) {
        g->mute = !g->mute;
        save_prefs();
        hud();
        return;
    }
    if (code == LV_EVENT_PRESSED) {
        switch (g->st) {
        case G_READY:
        case G_OVER:   new_game(); return;
        case G_PAUSED:
            g->st = G_RUN;
            g->last_ms = millis();
            show_card(nullptr, nullptr);
            g->need_full = true;
            return;
        case G_RUN:
            g->target_x = LV_CLAMP(4, x - SHIP_W / 2, GW - SHIP_W - 4);
            if (g->fire_cd < FIRE_EVERY - 4) fire();     // a tap fires too
            return;
        default: return;
        }
    }
    if (code == LV_EVENT_PRESSING && g->st == G_RUN)
        g->target_x = LV_CLAMP(4, x - SHIP_W / 2, GW - SHIP_W - 4);
}

void trip_game_tick(void) {
    if (!g || !shown) return;
    PixRect fl;
    const bool flushed = pix_take_flushed(&fl);
    if (g->st == G_WAVE && millis() - g->wave_ms > 1500) {
        new_wave();
        g->st = G_RUN;
        g->last_ms = millis();
        show_card(nullptr, nullptr);
    }
    if (g->st != G_RUN) { if (flushed) g->need_full = true; return; }
    if (flushed) add_dirty(fl);                  // LVGL painted over part of the field
    if (!pix_can_draw()) { g->need_full = true; return; }   // an overlay is up: wait
    const uint32_t now = millis();
    if (now - g->last_ms < FRAME_MS) return;
    g->last_ms = (now - g->last_ms > 4 * FRAME_MS) ? now : g->last_ms + FRAME_MS;
    step();
    if (g->st == G_RUN) present();
}

#endif  // TRIP_BUDDY

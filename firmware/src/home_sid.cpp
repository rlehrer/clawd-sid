// "Sid" page (home edition): 31 mini Clawds run in from the edges and line up
// as big block letters S I D, hold, a wave ripples through them, and a big
// Clawd below hops and says "Sid!" out loud (a 0.5 s clip baked into the
// firmware, src/home_sid_clip.h) with a speech bubble. A tap scatters them and
// they assemble again.
//
// Pixels: every Clawd is painted straight to the panel through trip_pix (as
// the actors do); each frame repaints only the union of where a Clawd was and
// where it is now. The LVGL page is black in the play area (y 56..420) except
// for the bubble, which only shows while nobody is running. Static state only.

#include "home.h"
#if TRIP_BUDDY && HOME_EDITION

#include <Arduino.h>
#include <lvgl.h>
#include "trip_pix.h"
#include "trip_internal.h"
#include "trip_sprites.h"
#include "trip_adpcm.h"
#include "hal/voice_hal.h"
#include "idle.h"
#include "theme.h"
#include "home_sid_clip.h"

LV_FONT_DECLARE(font_tiempos_56);
LV_FONT_DECLARE(font_styrene_20);

#define FRAME_MS 66
#define CELL_W   32
#define CELL_H   30
#define GRID_X   32                         // 13 columns * 32 = 416, centred
#define GRID_Y   86
#define SMALL    2                          // letter Clawds: 30 x 26
#define BIG      4                          // the speaker: 60 x 52
#define BIG_X    64
#define BIG_Y    330
#define IN_T     22                         // frames to run to the spot
#define OUT_T    16
#define MAX_C    32

static const PixRect PLAY = {0, 56, 480, 364};   // y 56..420

// S I D in a 13 x 5 grid.
static const char* const GLYPH[5] = {
    ".###.###.###.",
    "#.....#..#..#",
    ".##...#..#..#",
    "...#..#..#..#",
    "###..###.###.",
};

struct Mini {
    int16_t sx, sy, tx, ty;                 // from / to
    int16_t x, y;                           // now
    uint8_t delay, dur, col, scale;
    const PixArt* art;
    bool    flip;
    PixRect drawn;
};

enum Phase : uint8_t { P_IN, P_HOLD, P_SAY, P_IDLE, P_OUT };

static Mini      cl[MAX_C];
static int       n_cl = 0;                  // letter Clawds; cl[n_cl] is the big one
static Phase     phase = P_IN;
static uint16_t  t = 0, pt = 0;             // frames since show / since the phase began
static uint32_t  frame_ms = 0;
static bool      up = false;
static uint16_t  pal[10];
static lv_obj_t *bubble = nullptr, *hint = nullptr;
static int       blink_i = -1;
static uint16_t  blink_t = 0;
static volatile bool playing = false;

static inline PixRect R(int x, int y, int w, int h) { return PixRect{(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h}; }

static PixRect rect_of(const Mini& m) { return R(m.x, m.y, 15 * m.scale, 13 * m.scale); }

// ---- Sound ----
static void say_task(void*) {
    static int16_t pcm[IMA_BLOCK_SAMPLES];
    if (voice_hal_spk_begin(16000)) {
        uint32_t left = HOME_SID_CLIP_SAMPLES;
        for (uint32_t o = 0; o + IMA_BLOCK_BYTES <= HOME_SID_CLIP_BYTES && left > 0; o += IMA_BLOCK_BYTES) {
            int k = ima_decode_block(HOME_SID_CLIP + o, IMA_BLOCK_BYTES, pcm);
            if (k <= 0) break;
            if ((uint32_t)k > left) k = (int)left;
            left -= (uint32_t)k;
            if (!voice_hal_spk_write(pcm, k)) break;
        }
        voice_hal_spk_end();
    } else {
        Serial.println("sid: speaker busy");
    }
    playing = false;
    vTaskDelete(nullptr);
}

static void say_sid(void) {
    if (playing || !voice_hal_available()) return;
    playing = true;
    // Priority 3 like the phrase player: the I2S DMA must not starve while LVGL draws.
    if (xTaskCreate(say_task, "sid_say", 3072, nullptr, 3, nullptr) != pdPASS) playing = false;
}

// ---- Layout ----
static void edge_point(int16_t* x, int16_t* y) {
    switch (pix_rand() % 3) {
    case 0:  *x = -32; *y = (int16_t)pix_rand_range(60, 390); break;          // left
    case 1:  *x = 482; *y = (int16_t)pix_rand_range(60, 390); break;          // right
    default: *x = (int16_t)pix_rand_range(0, 450); *y = 422; break;          // bottom
    }
}

static void plan_in(bool from_here) {
    for (int i = 0; i < n_cl; i++) {
        Mini& m = cl[i];
        if (from_here) { m.sx = m.x; m.sy = m.y; }
        else { edge_point(&m.sx, &m.sy); m.x = m.sx; m.y = m.sy; }
        m.tx = (int16_t)(GRID_X + m.col * CELL_W);
        m.delay = (uint8_t)pix_rand_range(0, 18);
        m.dur = IN_T;
    }
}

static void plan_out(void) {
    for (int i = 0; i < n_cl; i++) {
        Mini& m = cl[i];
        m.sx = m.x; m.sy = m.y;
        // Away from the middle: left half leaves left, right half right, some down.
        int16_t ex, ey;
        edge_point(&ex, &ey);
        if (ey != 422) ex = m.x < 240 ? -32 : 482;
        m.tx = ex; m.ty = ey;
        m.delay = (uint8_t)pix_rand_range(0, 8);
        m.dur = OUT_T;
    }
}

static void setup_grid(void) {
    n_cl = 0;
    for (int r = 0; r < 5; r++)
        for (int c = 0; c < 13 && n_cl < MAX_C - 1; c++) {
            if (GLYPH[r][c] != '#') continue;
            Mini& m = cl[n_cl++];
            m.col = (uint8_t)c;
            m.scale = SMALL;
            m.ty = (int16_t)(GRID_Y + r * CELL_H);
            m.tx = (int16_t)(GRID_X + c * CELL_W);
            m.art = &CLAWD_A;
            m.flip = false;
            m.drawn = R(0, 0, 0, 0);
        }
    Mini& b = cl[n_cl];
    b.scale = BIG;
    b.x = b.sx = b.tx = BIG_X;
    b.y = b.sy = b.ty = BIG_Y;
    b.art = &CLAWD_A;
    b.flip = false;
    b.drawn = R(0, 0, 0, 0);
}

// ---- Paint ----
static void paint_all(const PixBand& band, void*) {
    const PixRect br = R(band.x, band.y, band.w, band.h);
    for (int i = 0; i <= n_cl; i++) {
        const Mini& m = cl[i];
        if (pix_overlap(br, rect_of(m))) pix_blit(band, *m.art, pal, m.x, m.y, m.scale, m.flip);
    }
}

static void present(Mini& m) {
    const PixRect now = rect_of(m);
    const PixRect r = pix_empty(m.drawn) ? now : pix_union(m.drawn, now);
    if (pix_present(r, PLAY, paint_all, nullptr)) m.drawn = now;
}

static inline int ease_out(int a, int b, int u, int d) {   // cubic ease-out, integer
    const float s = 1.0f - (float)u / d;
    return a + (int)lroundf((b - a) * (1.0f - s * s * s));
}

// Where Clawd i is this frame and which sprite. True if anything changed.
static bool step_mini(int i) {
    Mini& m = cl[i];
    int16_t x = m.x, y = m.y;
    const PixArt* art = &CLAWD_A;
    bool flip = m.flip;
    const bool moving_phase = phase == P_IN || phase == P_OUT;
    bool moving = false;
    if (moving_phase) {
        if (pt >= m.delay) {
            const int u = pt - m.delay;
            if (u < m.dur) {
                x = (int16_t)ease_out(m.sx, m.tx, u, m.dur);
                y = (int16_t)ease_out(m.sy, m.ty, u, m.dur);
                moving = true;
            } else { x = m.tx; y = m.ty; }
        }
        if (moving) { art = ((t / 3) & 1) ? &CLAWD_B : &CLAWD_A; flip = m.tx < m.sx; }
        else flip = false;
    } else {
        // The wave: arms up, column by column, left to right.
        const int ripple_every = phase == P_IDLE ? 90 : 36;
        const int ph = (int)pt % ripple_every - m.col * 2;
        if (ph >= 0 && ph < 6) art = &CLAWD_B;
        else if (i == blink_i && blink_t > 0) art = &CLAWD_BLINK;
        flip = false;
    }
    const bool changed = x != m.x || y != m.y || art != m.art || flip != m.flip;
    m.x = x; m.y = y; m.art = art; m.flip = flip;
    return changed;
}

static bool step_big(void) {
    Mini& b = cl[n_cl];
    int16_t y = BIG_Y;
    const PixArt* art = &CLAWD_A;
    if (phase == P_SAY && pt < 24) {
        // Two hops, arms up.
        const int u = pt % 12;
        y = (int16_t)(BIG_Y - (22 * 4 * u * (12 - u)) / (12 * 12));
        art = &CLAWD_B;
    } else if (n_cl == blink_i && blink_t > 0) {
        art = &CLAWD_BLINK;
    }
    const bool changed = y != b.y || art != b.art;
    b.y = y; b.art = art;
    return changed;
}

static bool all_home(void) {
    for (int i = 0; i < n_cl; i++) if (pt < cl[i].delay + cl[i].dur) return false;
    return true;
}

static void set_phase(Phase p) {
    phase = p;
    pt = 0;
    if (p == P_SAY) {
        if (bubble) lv_obj_clear_flag(bubble, LV_OBJ_FLAG_HIDDEN);
        say_sid();
    }
    if ((p == P_OUT || p == P_IN || p == P_IDLE) && bubble) lv_obj_add_flag(bubble, LV_OBJ_FLAG_HIDDEN);
}

// ---- Public ----
void home_sid_build(lv_obj_t* page) {
    bubble = lv_obj_create(page);
    lv_obj_set_size(bubble, 250, 96);
    lv_obj_set_pos(bubble, BIG_X + 60 * 1 + 40, BIG_Y - 40);
    lv_obj_set_style_radius(bubble, 40, 0);
    lv_obj_set_style_bg_color(bubble, lv_color_hex(0xFFFFFF), 0);
    lv_obj_set_style_bg_opa(bubble, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(bubble, 0, 0);
    lv_obj_set_style_pad_all(bubble, 0, 0);
    lv_obj_clear_flag(bubble, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(bubble, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(bubble, LV_OBJ_FLAG_EVENT_BUBBLE);
    lv_obj_t* l = lv_label_create(bubble);
    lv_obj_set_style_text_font(l, &font_tiempos_56, 0);
    lv_obj_set_style_text_color(l, lv_color_hex(0x141413), 0);
    lv_label_set_text(l, "Sid!");
    lv_obj_center(l);
    lv_obj_add_flag(bubble, LV_OBJ_FLAG_HIDDEN);
    hint = lv_label_create(page);
    lv_obj_set_style_text_font(hint, &font_styrene_20, 0);
    lv_obj_set_style_text_color(hint, THEME_DIM, 0);
    lv_obj_set_width(hint, 440);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_pos(hint, 20, 446);
    lv_label_set_text(hint, "Tap: again");
    for (int i = 0; i < 10; i++) pal[i] = CLAWD_PAL[i];
}

void home_sid_show(void) {
    up = true;
    t = 0;
    frame_ms = 0;
    blink_i = -1;
    setup_grid();
    plan_in(false);
    set_phase(P_IN);
    PixRect fl;
    pix_take_flushed(&fl);
}

void home_sid_hide(void) {
    up = false;
    bubble = nullptr;                        // the page is deleted when left
    hint = nullptr;
}

void home_sid_tap(void) {
    if (!up) return;
    idle_note_activity();
    if (phase == P_IN || phase == P_OUT) return;
    plan_out();
    set_phase(P_OUT);
}

// Repaint whatever LVGL flushed over our Clawds (a page switch, the bubble going away).
static void repaint_flushed(void) {
    PixRect fl;
    if (!pix_take_flushed(&fl)) return;
    for (int i = 0; i <= n_cl; i++)
        if (pix_overlap(fl, rect_of(cl[i]))) { cl[i].drawn = R(0, 0, 0, 0); present(cl[i]); }
}

void home_sid_tick(void) {
    if (!up) return;
    if (trip_ui_banner_visible() || idle_is_asleep() || !pix_can_draw()) return;
    const uint32_t now = millis();
    if (now - frame_ms < FRAME_MS) return;
    frame_ms = now;
    repaint_flushed();
    t++;
    pt++;
    if (blink_t) blink_t--;
    else if (phase == P_IDLE && pix_rand() % 25 == 0) { blink_i = pix_rand_range(0, n_cl); blink_t = 3; }

    switch (phase) {
    case P_IN:   if (all_home()) set_phase(P_HOLD); break;
    case P_HOLD: if (pt >= 6) set_phase(P_SAY); break;
    case P_SAY:  if (pt >= 50) set_phase(P_IDLE); break;
    case P_OUT:
        if (all_home()) { plan_in(false); set_phase(P_IN); }
        break;
    default: break;
    }
    for (int i = 0; i < n_cl; i++) if (step_mini(i) || pix_empty(cl[i].drawn)) present(cl[i]);
    if (step_big() || pix_empty(cl[n_cl].drawn)) present(cl[n_cl]);
}

#endif

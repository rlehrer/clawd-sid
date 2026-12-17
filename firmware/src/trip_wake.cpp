// Trip Buddy "Clawd alarm" page. See trip_wake.h.
//
// Layout (480 x 480):
//   top     "Clawd alarm" (Tiempos 34)
//   lane A  y 64..130   a mini Clawd (trip_actors.h, scale 3)
//   middle  y 138..314  LVGL: "Wake in" / "6h 12m" (120 px digits) / "6:30 AM - tap to change";
//           moves a few px every minute (burn-in: it is on all night)
//   lanes B, C  y 324..390 and 398..464  two more mini Clawds while counting down;
//           otherwise the "stage" for the big Clawd (scale 6) sleeping, stirring,
//           bouncing.
// Mini Clawds and the big one are painted straight to the panel through
// trip_pix (the page is black there); each frame repaints the union of where
// a sprite was and where it is now. Static state only, nothing allocated.
#if TRIP_BUDDY

#include "trip_wake.h"

#include <Arduino.h>
#include "trip_internal.h"
#include "trip_data.h"
#include "trip_logic.h"
#include "trip_actors.h"
#include "trip_sprites.h"
#include "trip_saver.h"
#include "idle.h"
#include "theme.h"

LV_FONT_DECLARE(font_trip_clock_120);
LV_FONT_DECLARE(font_tiempos_56);

#define FRAME_MS     66
#define STIR_S       300                      // the last 5 minutes: Clawd stirs
#define MORNING_MS   60000UL                  // "Good morning!" after the alarm is stopped
#define DIM_AFTER_MS (2UL * 60UL * 1000UL)    // no touch this long: dimmer text and Clawds
#define SHIFT_MS     60000UL
#define BOX_X 20
#define BOX_Y 138
#define BOX_W 440
#define BOX_H 176
#define LANES 3
static const int16_t LANE_Y[LANES] = {64, 324, 398};
#define BIG    6                              // the big Clawd's scale
#define BIG_W  (15 * BIG)
#define GROUND 464
#define BIG_X  ((480 - BIG_W) / 2)

static const PixRect SCREEN = {0, 0, 480, 480};

enum WakeMode : uint8_t { WM_NONE, WM_COUNT, WM_STIR, WM_RING, WM_MORNING };

static lv_obj_t *w_box, *w_l1, *w_count, *w_big, *w_l3;
static lv_font_t f_count;                     // 120 px digits, "h" / "m" / "s" from Tiempos 56
static char      c_l1[40], c_count[24], c_big[32], c_l3[48];
static bool      up = false, dim = false;
static WakeMode  mode = WM_NONE;
static uint32_t  frame_ms = 0, text_ms = 0, shift_ms = 0;
static uint16_t  t = 0;                       // frames since the mode began
static int       sx = 0, sy = 0;              // burn-in offset of the text block

static TripActor  act[LANES];
static uint32_t   next_ms[LANES];
static TripActPal pal;

// The big Clawd: what is drawn now / was drawn last.
struct Stage {
    const PixArt* art;                        // null: nothing
    int16_t x, y;
    bool    z;
    uint16_t zt;
};
static Stage   st_drawn = {nullptr, 0, 0, false, 0};
static PixRect st_rect = {0, 0, 0, 0};

static inline PixRect R(int x, int y, int w, int h) { return PixRect{(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h}; }

// ---- Text ----
static void set_text(lv_obj_t* l, char* cache, size_t n, const char* s) {
    if (!strcmp(cache, s)) return;
    strlcpy(cache, s, n);
    lv_label_set_text(l, cache);
}

static void show_obj(lv_obj_t* o, bool on) {
    if (on == !lv_obj_has_flag(o, LV_OBJ_FLAG_HIDDEN)) return;   // no change, no redraw
    if (on) lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
    else    lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
}

static void fmt_alarm_time(char* buf, size_t n) {
    const int64_t at = trip_wake_at();
    if (at && trip_clock_ok()) {
        struct tm tm;
        trip_localtime((time_t)at, trip_here_posix(), &tm);
        trip_fmt_time12(&tm, buf, n);
        return;
    }
    int h = 7, m = 0;
    trip_wake_get(&h, &m);
    int h12 = h % 12;
    if (!h12) h12 = 12;
    snprintf(buf, n, "%d:%02d %s", h12, m, h < 12 ? "AM" : "PM");
}

// Colours follow the mode and the dimming (set only when those change: a
// style change redraws the label).
static void apply_colors(void) {
    const lv_color_t text = dim ? THEME_DIM : THEME_TEXT;
    lv_obj_set_style_text_color(w_l1, dim ? lv_color_hex(0x4a4945) : THEME_DIM, 0);
    lv_obj_set_style_text_color(w_count, text, 0);
    lv_obj_set_style_text_color(w_l3, dim ? lv_color_hex(0x7a4535) : THEME_ACCENT, 0);
    lv_obj_set_style_text_color(w_big, (mode == WM_RING || mode == WM_MORNING) ? THEME_ACCENT : text, 0);
}

static void refresh_text(void) {
    if (!w_box) return;
    char a[40], b[48], cd[24];
    bool count = false;
    switch (mode) {
    case WM_COUNT:
    case WM_STIR: {
        const int64_t at = trip_wake_at();
        trip_fmt_wake(at - (int64_t)trip_now(), cd, sizeof(cd));
        set_text(w_l1, c_l1, sizeof(c_l1), "Wake in");
        set_text(w_count, c_count, sizeof(c_count), cd);
        fmt_alarm_time(a, sizeof(a));
        snprintf(b, sizeof(b), "%s - tap to change", a);
        set_text(w_l3, c_l3, sizeof(c_l3), b);
        count = true;
        break;
    }
    case WM_RING:
        fmt_alarm_time(a, sizeof(a));
        set_text(w_l1, c_l1, sizeof(c_l1), a);
        set_text(w_big, c_big, sizeof(c_big), "Good morning!");
        set_text(w_l3, c_l3, sizeof(c_l3), "Tap anywhere to stop");
        break;
    case WM_MORNING:
        set_text(w_l1, c_l1, sizeof(c_l1), "");
        set_text(w_big, c_big, sizeof(c_big), "Good morning!");
        set_text(w_l3, c_l3, sizeof(c_l3), "Tap to set the next one");
        break;
    default:
        if (trip_wake_get(nullptr, nullptr)) {     // set, but the clock isn't known yet
            fmt_alarm_time(a, sizeof(a));
            snprintf(b, sizeof(b), "Alarm %s", a);
            set_text(w_l1, c_l1, sizeof(c_l1), b);
            set_text(w_big, c_big, sizeof(c_big), "No clock yet");
            set_text(w_l3, c_l3, sizeof(c_l3), "Rings once the time is known");
        } else {
            set_text(w_l1, c_l1, sizeof(c_l1), "Clawd is asleep");
            set_text(w_big, c_big, sizeof(c_big), "Tap to set alarm");
            set_text(w_l3, c_l3, sizeof(c_l3), "Rings once, even offline");
        }
        break;
    }
    show_obj(w_count, count);
    show_obj(w_big, !count);
    show_obj(w_l1, c_l1[0] != '\0');
}

// ---- Mini Clawds ----
static void paint_act(const PixBand& b, void* ctx) { trip_act_paint(b, *(const TripActor*)ctx, pal); }

static void lane_end(int i, uint32_t gap) {
    TripActor& a = act[i];
    if (a.kind != TA_NONE) {
        a.kind = TA_NONE;
        if (!pix_empty(a.drawn)) pix_present(a.drawn, SCREEN, paint_act, &a);   // paints nothing: erases
    }
    a.drawn = R(0, 0, 0, 0);
    next_ms[i] = millis() + gap;
}

static void lane_redraw(TripActor& a, const PixRect& old) {
    const PixRect now = trip_act_rect(a);
    if (pix_present(pix_union(old, now), SCREEN, paint_act, &a)) a.drawn = now;
}

static uint8_t pick_kind(bool celebrate) {
    if (celebrate) return (pix_rand() & 1) ? TA_WAVE : TA_JUGGLE;
    // Mostly the alarm page's own moves, now and then a walk-on or a peek.
    static const uint8_t K[] = {TA_SLEEP, TA_SLEEP, TA_SWEEP, TA_SWEEP, TA_JUGGLE, TA_JUGGLE, TA_FISH, TA_FISH,
                                TA_READ, TA_READ, TA_TRIP, TA_TRIP, TA_WALK, TA_WAVE, TA_PEEK};
    return K[pix_rand() % sizeof(K)];
}

static void lane_tick(int i, bool allow, bool celebrate) {
    TripActor& a = act[i];
    if (a.kind != TA_NONE) {
        const PixRect old = a.drawn;
        if (!trip_act_step(a)) { lane_end(i, celebrate ? 300 : (uint32_t)pix_rand_range(2000, 7000)); return; }
        lane_redraw(a, old);
        return;
    }
    if (!allow || (int32_t)(millis() - next_ms[i]) < 0) return;
    const uint8_t k = pick_kind(celebrate);
    trip_act_begin(a, k, LANE_Y[i], (pix_rand() & 1) ? 1 : -1);
    if (k == TA_SLEEP) a.x = (int16_t)pix_rand_range(24, 480 - 24 - TRIP_ACT_CW - 24);
    lane_redraw(a, R(0, 0, 0, 0));
}

// ---- The big Clawd ----
static PixRect stage_rect(const Stage& s) {
    if (!s.art) return R(0, 0, 0, 0);
    PixRect r = R(s.x, s.y, BIG_W, s.art->h * BIG);
    if (s.z) r = pix_union(r, R(s.x + BIG_W - 10, s.y - 62, 44, 62));
    return r;
}

static void paint_stage(const PixBand& b, void* ctx) {
    const Stage& s = *(const Stage*)ctx;
    if (!s.art) return;
    pix_blit(b, *s.art, pal.clawd, s.x, s.y, BIG);
    if (!s.z) return;
    for (int k = 0; k < 2; k++) {               // two z's float up, one after the other
        const int ph = (int)((s.zt + k * 30) % 60);
        if (ph >= 45) continue;
        const int zs = ph < 20 ? 3 : 4;
        pix_blit(b, ZZZ, pal.z, s.x + BIG_W - 10 + ph / 3 + k * 10, s.y - 16 - ph * 2 / 3, zs);
    }
}

static void stage_frame(Stage* s) {
    s->art = nullptr;
    s->x = BIG_X;
    s->z = false;
    s->zt = t;
    const int stand_y = GROUND - 13 * BIG, loaf_y = GROUND - 8 * BIG;
    switch (mode) {
    case WM_NONE:
        s->art = &CLAWD_SLEEP; s->y = loaf_y; s->z = true;
        break;
    case WM_STIR: {
        const int64_t r = trip_wake_at() - (int64_t)trip_now();
        if (r > 120) {                           // fast asleep, a twitch now and then
            s->art = &CLAWD_SLEEP; s->y = loaf_y; s->z = true;
            if (t % 60 < 8) s->x += ((t / 2) & 1) ? 4 : -4;
        } else if (r > 60) {                     // stirring: an eye cracks open, wriggles
            s->art = (t % 50) < 30 ? &CLAWD_SLEEP : &CLAWD_LOAF_PEEK; s->y = loaf_y;
            if (t % 40 < 6) s->x += ((t / 2) & 1) ? 5 : -5;
        } else if (r > 20) {                     // eyes open, blinking
            s->art = (t % 45) >= 41 ? &CLAWD_SLEEP : &CLAWD_LOAF_OPEN; s->y = loaf_y;
        } else {                                 // up on his feet, stretching
            const int ph = t % 60;
            s->art = (ph >= 20 && ph < 32) ? &CLAWD_B : (ph >= 56 ? &CLAWD_BLINK : &CLAWD_A);
            s->y = stand_y;
        }
        break;
    }
    case WM_RING: {                              // jumps awake and bounces, side to side
        const int P = 18, u = t % P;
        const int h = 60 * 4 * u * (P - u) / (P * P);
        s->art = (u < 2 || u > P - 2) ? &CLAWD_A : &CLAWD_B;
        s->y = stand_y - h;
        s->x += ((t / P) & 1) ? 8 : -8;
        break;
    }
    case WM_MORNING:                             // standing, waving
        s->art = ((t / 6) & 1) ? &CLAWD_B : &CLAWD_A;
        s->y = stand_y;
        break;
    default:
        break;
    }
}

static void stage_tick(void) {
    static Stage now;
    stage_frame(&now);
    const PixRect r = stage_rect(now);
    if (!now.art && pix_empty(st_rect)) return;
    if (pix_present(pix_union(st_rect, r), SCREEN, paint_stage, &now)) {
        st_drawn = now;
        st_rect = r;
    }
}

// ---- Mode ----
static WakeMode compute_mode(void) {
    if (trip_wake_ringing()) return WM_RING;
    const uint32_t d = trip_wake_done_ms();
    if (d && millis() - d < MORNING_MS) return WM_MORNING;
    const int64_t at = trip_wake_at();
    if (!at || !trip_clock_ok()) return WM_NONE;
    return (at - (int64_t)trip_now() <= STIR_S) ? WM_STIR : WM_COUNT;
}

static void set_mode(WakeMode m) {
    mode = m;
    t = 0;
    // Lanes B and C belong to the big Clawd outside the countdown; lane A
    // only celebrates while ringing.
    if (m != WM_COUNT) { lane_end(1, 0); lane_end(2, 0); }
    if (m != WM_COUNT && m != WM_STIR) lane_end(0, m == WM_RING ? 200 : 0);
    if (m == WM_COUNT) for (int i = 0; i < LANES; i++) next_ms[i] = millis() + 500 + i * 1800;
    if (m == WM_RING || m == WM_MORNING) {       // never dim then
        dim = false;
        trip_act_pal(&pal, 100);
    }
    apply_colors();
    refresh_text();
    Serial.printf("wake page: mode %d\n", (int)m);
}

// ---- LVGL ----
static lv_obj_t* text_label(lv_obj_t* parent, const lv_font_t* f, int w) {
    lv_obj_t* l = lv_label_create(parent);
    lv_obj_set_style_text_font(l, f, 0);
    lv_obj_set_style_text_align(l, LV_TEXT_ALIGN_CENTER, 0);
    if (w) {
        lv_obj_set_width(l, w);
        lv_label_set_long_mode(l, LV_LABEL_LONG_WRAP);
    }
    lv_label_set_text(l, "");
    lv_obj_add_flag(l, LV_OBJ_FLAG_EVENT_BUBBLE);
    return l;
}

void trip_wake_build(lv_obj_t* page, const lv_font_t* small, const lv_font_t* body, const lv_font_t* title) {
    (void)small;
    f_count = font_trip_clock_120;
    f_count.fallback = &font_tiempos_56;        // the clock font is digits and ':' only
    lv_obj_t* hdr = lv_label_create(page);
    lv_obj_set_style_text_font(hdr, title, 0);
    lv_obj_set_style_text_color(hdr, THEME_TEXT, 0);
    lv_obj_set_pos(hdr, 24, 18);
    lv_label_set_text(hdr, "Clawd alarm");
    lv_obj_add_flag(hdr, LV_OBJ_FLAG_EVENT_BUBBLE);

    w_box = lv_obj_create(page);
    lv_obj_set_pos(w_box, BOX_X, BOX_Y);
    lv_obj_set_size(w_box, BOX_W, BOX_H);
    lv_obj_set_style_bg_opa(w_box, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(w_box, 0, 0);
    lv_obj_set_style_pad_all(w_box, 0, 0);
    lv_obj_set_style_pad_row(w_box, 6, 0);
    lv_obj_set_flex_flow(w_box, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_flex_align(w_box, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_clear_flag(w_box, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(w_box, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(w_box, LV_OBJ_FLAG_EVENT_BUBBLE);
    w_l1 = text_label(w_box, body, BOX_W);
    w_count = text_label(w_box, &f_count, 0);
    w_big = text_label(w_box, &font_tiempos_56, BOX_W);
    w_l3 = text_label(w_box, body, BOX_W);
    lv_label_set_long_mode(w_l3, LV_LABEL_LONG_DOT);
    lv_obj_set_height(w_l3, lv_font_get_line_height(body));
    trip_act_pal(&pal, 100);
}

void trip_wake_show(void) {
    up = true;
    for (int i = 0; i < LANES; i++) {
        act[i].kind = TA_NONE;
        act[i].drawn = R(0, 0, 0, 0);
    }
    st_drawn.art = nullptr;
    st_rect = R(0, 0, 0, 0);                    // the page was just repainted black
    c_l1[0] = c_count[0] = c_big[0] = c_l3[0] = '\0';
    dim = false;
    trip_act_pal(&pal, 100);
    sx = 0;
    sy = 0;
    lv_obj_set_pos(w_box, BOX_X, BOX_Y);
    shift_ms = millis();
    set_mode(compute_mode());
    PixRect fl;
    pix_take_flushed(&fl);
}

void trip_wake_hide(void) { up = false; }

void trip_wake_tick(void) {
    if (!up) return;
    const uint32_t now = millis();
    const WakeMode m = compute_mode();
    if (m != mode) set_mode(m);

    // Dim after a while without a touch (it is a bedside page), back on a touch.
    const bool want_dim = (mode == WM_COUNT || mode == WM_STIR || mode == WM_NONE) && trip_saver_idle_ms() > DIM_AFTER_MS;
    if (want_dim != dim) {
        dim = want_dim;
        trip_act_pal(&pal, dim ? 50 : 100);
        apply_colors();
    }
    if (now - text_ms >= 1000) {                // the countdown (seconds in the last minute)
        text_ms = now;
        refresh_text();
    }
    if (now - shift_ms >= SHIFT_MS) {           // burn-in: the text block wanders a little
        shift_ms = now;
        sx = pix_rand_range(-10, 10);
        sy = pix_rand_range(-4, 4);
        lv_obj_set_pos(w_box, BOX_X + sx, BOX_Y + sy);
    }

    // Our pixels never share an area with LVGL's (lanes vs. the text block) and
    // are repainted every frame, so a flush needs no special care.
    PixRect fl;
    pix_take_flushed(&fl);
    if (trip_ui_banner_visible() || idle_is_asleep() || !pix_can_draw()) return;
    if (now - frame_ms < FRAME_MS) return;
    frame_ms = now;
    t++;

    const bool count = mode == WM_COUNT, ring = mode == WM_RING;
    lane_tick(0, count || ring, ring);
    lane_tick(1, count, false);
    lane_tick(2, count, false);
    stage_tick();
}

#endif  // TRIP_BUDDY

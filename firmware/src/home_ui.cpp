// Home edition screens. Everything big (the owner reads at the largest text
// size): nothing smaller than Styrene 24, tap targets at least 66 px.
//
//   Home     city clock + date, weather, tide summary, Clawd alarm chip, Wi-Fi
//   Tides    a day's tide curve (NOAA), highs and lows; tap / swipe up-down = other days
//   Fishing  waves, wind, water temp, first light / sunrise / sunset, moon, bite times
//   Setup    QR code to join "Clawd-Setup" + steps (the captive portal runs meanwhile)
//   Face, Clawd alarm, Game: the shared trip pages (trip_face / trip_wake / trip_game)
//   Alarm editor (Clawd alarm only), screensaver clock
//
// Tides, Fishing, Setup and the editor are built when shown and deleted when
// left (heap: the C6 has no PSRAM, see TRIP_BUDDY.md "Memory").

#include "home.h"
#if TRIP_BUDDY && HOME_EDITION

#include <Arduino.h>
#include <lvgl.h>
#include <math.h>
#include <esp_heap_caps.h>
#include "src/libs/qrcode/qrcodegen.h"
#include "trip_internal.h"
#include "trip_logic.h"
#include "trip_game.h"
#include "trip_saver.h"
#include "trip_face.h"
#include "trip_wake.h"
#include "trip_mem.h"
#include "splash.h"
#include "idle.h"
#include "theme.h"
#include "ui.h"
#include "hal/board_caps.h"
#include "trip_sprites.h"
#include "chime.h"

LV_FONT_DECLARE(font_trip_clock_120);
LV_FONT_DECLARE(font_trip_sym_24);
LV_FONT_DECLARE(font_trip_sym_28);
LV_FONT_DECLARE(font_trip_sym_34);
LV_FONT_DECLARE(font_styrene_20);
LV_FONT_DECLARE(font_styrene_24);
LV_FONT_DECLARE(font_styrene_28);
LV_FONT_DECLARE(font_styrene_48);
LV_FONT_DECLARE(font_tiempos_34);
LV_FONT_DECLARE(font_tiempos_56);

static lv_font_t f_small, f_body, f_title, f_big;   // house fonts + a fallback for ° – … etc.
static int16_t W = 480, H = 480;
#define M 20
#define PAD_X 16
#define PAD_Y 12
#define TOP_RIGHT_INSET (M + 64)               // the battery icon's corner

enum {
    ACT_NONE = 0,
    ACT_ALARM = 1,      // Home: the alarm chip -> Clawd alarm editor
    ACT_WIFI = 2,       // Home: Wi-Fi -> setup
    ACT_TIDE = 3,       // Home: tide panel -> Tides
    ACT_CHART = 4,      // Tides: next day
    ACT_SETUP_CLOSE = 5,
    ACT_ED_HOUR = 9, ACT_ED_MIN = 10, ACT_ED_AMPM = 11,
    ACT_ED_HDN = 12, ACT_ED_HUP = 13, ACT_ED_MDN = 14, ACT_ED_MUP = 15,
    ACT_ED_SAVE = 17, ACT_ED_DELETE = 18,
};

static lv_obj_t* ui_scr = nullptr;
static lv_obj_t *pg_home = nullptr, *pg_tides = nullptr, *pg_fish = nullptr, *pg_setup = nullptr;
static lv_obj_t *pg_sid = nullptr;
static lv_obj_t *pg_game = nullptr, *pg_face = nullptr, *pg_wake = nullptr, *pg_saver = nullptr, *pg_alset = nullptr;
static bool sv_face = false;
static screen_t shown = SCREEN_SPLASH;

// Home
static lv_obj_t *h_city, *h_wx, *h_temp, *h_clock, *h_ampm, *h_date, *h_wxline;
static lv_obj_t *h_tide, *h_t1, *h_t2, *h_t3;
static lv_obj_t *h_alarm, *h_alarm_ic, *h_alarm_lbl, *h_wifi, *h_wifi_ic, *h_wifi_lbl, *h_status;
// Tides
static lv_obj_t *t_title, *t_sub, *t_chart, *t_rows[4], *t_hint;
static int tide_day = 0;               // 0 = today
// Fishing
static lv_obj_t *f_title_l, *f_sea[3], *f_sky[3], *f_bite[3], *f_hint;
// Setup
static lv_obj_t *s_title, *s_qr, *s_steps, *s_foot;
static uint8_t  qr_buf[qrcodegen_BUFFER_LEN_FOR_VERSION(5)];
static bool     qr_ok = false;
static char     s_joining[33] = "";
static uint32_t s_joining_ms = 0;
// Editor
static lv_obj_t *ed_view, *ed_title, *ed_hbox, *ed_hlbl, *ed_mbox, *ed_mlbl, *ed_ampm_lbl, *ed_del, *ed_del_lbl;
static bool ed_open = false;
static int  ed_h = 7, ed_m = 0, ed_field = 0;
// Saver
static lv_obj_t *sv_box, *sv_time, *sv_ampm, *sv_line1, *sv_line2;
static bool      sv_deep = false;
#define SV_W 400
#define SV_H 152

// Data for the pages (copied from the net task on refresh).
static HomeWx     d_city, d_spot;
static HomeMarine d_marine;
static HomeWater  d_water;
static HlTides    d_tides;

static void page_event_cb(lv_event_t* e);

// ---------------------------------------------------------------------------
// Builders (same look as trip_ui.cpp)
// ---------------------------------------------------------------------------

static lv_obj_t* label(lv_obj_t* parent, const lv_font_t* font, lv_color_t color, int x, int y, int w = 0, int h = 0) {
    lv_obj_t* l = lv_label_create(parent);
    lv_label_set_text(l, "");
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_obj_set_pos(l, x, y);
    if (w) {
        lv_obj_set_width(l, w);
        lv_label_set_long_mode(l, LV_LABEL_LONG_DOT);
        lv_obj_set_height(l, h ? h : lv_font_get_line_height(font));
    } else if (h) {
        lv_obj_set_height(l, h);
    }
    return l;
}

static lv_obj_t* box(lv_obj_t* parent, int x, int y, int w, int h, int radius, lv_color_t c) {
    lv_obj_t* o = lv_obj_create(parent);
    lv_obj_set_pos(o, x, y);
    lv_obj_set_size(o, w, h);
    lv_obj_set_style_radius(o, radius, 0);
    lv_obj_set_style_bg_color(o, c, 0);
    lv_obj_set_style_bg_opa(o, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(o, 0, 0);
    lv_obj_set_style_pad_all(o, 0, 0);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(o, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(o, LV_OBJ_FLAG_EVENT_BUBBLE);
    return o;
}

static lv_obj_t* panel(lv_obj_t* parent, int x, int y, int w, int h, int action) {
    lv_obj_t* p = box(parent, x, y, w, h, 8, THEME_PANEL);
    lv_obj_set_style_pad_hor(p, PAD_X, 0);
    lv_obj_set_style_pad_ver(p, PAD_Y, 0);
    if (action) {
        lv_obj_add_flag(p, LV_OBJ_FLAG_CLICKABLE);
        lv_obj_set_user_data(p, (void*)(intptr_t)action);
        lv_obj_set_style_bg_color(p, THEME_BAR_BG, LV_STATE_PRESSED);
    }
    return p;
}

static lv_obj_t* button(lv_obj_t* parent, int x, int y, int w, int h, int action, lv_color_t bg) {
    lv_obj_t* b = box(parent, x, y, w, h, 14, bg);
    lv_obj_add_flag(b, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_user_data(b, (void*)(intptr_t)action);
    lv_obj_set_style_bg_color(b, THEME_BAR_BG, LV_STATE_PRESSED);
    return b;
}

static lv_obj_t* button_label(lv_obj_t* b, const lv_font_t* font, const char* text, lv_color_t color) {
    lv_obj_t* l = lv_label_create(b);
    lv_obj_set_style_text_font(l, font, 0);
    lv_obj_set_style_text_color(l, color, 0);
    lv_label_set_text(l, text);
    lv_obj_center(l);
    return l;
}

static lv_obj_t* page(lv_obj_t* scr) {
    lv_obj_t* p = lv_obj_create(scr);
    lv_obj_set_size(p, W, H);
    lv_obj_set_pos(p, 0, 0);
    lv_obj_set_style_bg_color(p, THEME_BG, 0);
    lv_obj_set_style_bg_opa(p, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(p, 0, 0);
    lv_obj_set_style_pad_all(p, 0, 0);
    lv_obj_set_style_radius(p, 0, 0);
    lv_obj_clear_flag(p, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_clear_flag(p, LV_OBJ_FLAG_GESTURE_BUBBLE);
    lv_obj_add_event_cb(p, page_event_cb, LV_EVENT_ALL, nullptr);
    lv_obj_add_flag(p, LV_OBJ_FLAG_HIDDEN);
    return p;
}

// ---- Drawing helpers ----
static void fill_circle(lv_layer_t* layer, int cx, int cy, int r, lv_color_t c) {
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = c;
    d.bg_opa = LV_OPA_COVER;
    d.radius = LV_RADIUS_CIRCLE;
    const lv_area_t a = {cx - r, cy - r, cx + r, cy + r};
    lv_draw_rect(layer, &d, &a);
}

static void fill_rect(lv_layer_t* layer, int x1, int y1, int x2, int y2, int r, lv_color_t c, lv_opa_t opa = LV_OPA_COVER) {
    lv_draw_rect_dsc_t d;
    lv_draw_rect_dsc_init(&d);
    d.bg_color = c;
    d.bg_opa = opa;
    d.radius = r;
    const lv_area_t a = {x1, y1, x2, y2};
    lv_draw_rect(layer, &d, &a);
}

static void stroke(lv_layer_t* layer, int x1, int y1, int x2, int y2, int w, lv_color_t c) {
    lv_draw_line_dsc_t d;
    lv_draw_line_dsc_init(&d);
    d.color = c;
    d.width = w;
    d.round_start = 1;
    d.round_end = 1;
    d.p1.x = x1; d.p1.y = y1;
    d.p2.x = x2; d.p2.y = y2;
    lv_draw_line(layer, &d);
}

static void ring_arc(lv_layer_t* l, int cx, int cy, int r, int a0, int a1, int w, lv_color_t c) {
    lv_draw_arc_dsc_t d;
    lv_draw_arc_dsc_init(&d);
    d.center.x = cx; d.center.y = cy;
    d.radius = (uint16_t)r;
    d.start_angle = a0; d.end_angle = a1;
    d.width = w;
    d.rounded = 1;
    d.color = c;
    lv_draw_arc(l, &d);
}

static void text_at(lv_layer_t* l, const lv_font_t* f, lv_color_t c, int x, int y, const char* s) {
    lv_draw_label_dsc_t d;
    lv_draw_label_dsc_init(&d);
    d.font = f;
    d.color = c;
    d.text = s;
    d.text_local = 1;
    const lv_area_t a = {x, y, x + 120, y + lv_font_get_line_height(f)};
    lv_draw_label(l, &d, &a);
}

// ---- Weather glyph (no icon font) ----
#define WX_NIGHT 0x10
static void cloud(lv_layer_t* l, int x, int y, lv_color_t c) {
    fill_rect(l, x + 4, y + 16, x + 40, y + 30, 7, c);
    fill_circle(l, x + 15, y + 17, 8, c);
    fill_circle(l, x + 26, y + 13, 10, c);
}

static void wx_draw_cb(lv_event_t* e) {
    lv_obj_t* o = (lv_obj_t*)lv_event_get_current_target(e);
    lv_layer_t* l = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    const int x = a.x1, y = a.y1;
    const lv_color_t SUN = lv_color_hex(0xF5C542), CLOUD = lv_color_hex(0xC9CDD3), RAIN = lv_color_hex(0x5AA9FF),
                     FOG = lv_color_hex(0x9AA0A6), MOON = lv_color_hex(0xE8E3C8);
    const int code = (int)(intptr_t)lv_obj_get_user_data(o);
    if (code & WX_NIGHT) {
        const int k = code & ~WX_NIGHT;
        const int cx = k == TWX_PARTLY ? x + 15 : x + 22, cy = k == TWX_PARTLY ? y + 12 : y + 18;
        const int r = k == TWX_PARTLY ? 10 : 13;
        fill_circle(l, cx, cy, r, MOON);
        fill_circle(l, cx + r / 2 + 2, cy - r / 2, r - 1, THEME_BG);
        if (k == TWX_PARTLY) cloud(l, x + 3, y + 4, CLOUD);
        return;
    }
    switch (code) {
    case TWX_SUN:
        fill_circle(l, x + 22, y + 18, 10, SUN);
        for (int k = 0; k < 8; k++) {
            const float ang = k * 0.785398f, c = cosf(ang), sn = sinf(ang);
            stroke(l, x + 22 + (int)lroundf(c * 14), y + 18 + (int)lroundf(sn * 14), x + 22 + (int)lroundf(c * 17),
                   y + 18 + (int)lroundf(sn * 17), 3, SUN);
        }
        break;
    case TWX_PARTLY: fill_circle(l, x + 15, y + 11, 9, SUN); cloud(l, x + 3, y + 4, CLOUD); break;
    case TWX_CLOUD: cloud(l, x, y + 2, CLOUD); break;
    case TWX_FOG:
        stroke(l, x + 6, y + 10, x + 38, y + 10, 3, FOG);
        stroke(l, x + 2, y + 18, x + 34, y + 18, 3, FOG);
        stroke(l, x + 8, y + 26, x + 40, y + 26, 3, FOG);
        break;
    case TWX_RAIN:
        cloud(l, x, y - 3, CLOUD);
        for (int k = 0; k < 3; k++) stroke(l, x + 14 + 8 * k, y + 29, x + 11 + 8 * k, y + 34, 3, RAIN);
        break;
    case TWX_SNOW:
        cloud(l, x, y - 3, CLOUD);
        for (int k = 0; k < 3; k++) fill_circle(l, x + 13 + 9 * k, y + 32, 2, THEME_TEXT);
        break;
    case TWX_STORM:
        cloud(l, x, y - 3, CLOUD);
        stroke(l, x + 25, y + 25, x + 20, y + 30, 3, SUN);
        stroke(l, x + 20, y + 30, x + 25, y + 30, 3, SUN);
        stroke(l, x + 25, y + 30, x + 21, y + 35, 3, SUN);
        break;
    default: break;
    }
}

static lv_obj_t* wx_glyph(lv_obj_t* parent, int x, int y) {
    lv_obj_t* o = box(parent, x, y, 44, 36, 0, THEME_BG);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_set_user_data(o, (void*)(intptr_t)TWX_NONE);
    lv_obj_add_event_cb(o, wx_draw_cb, LV_EVENT_DRAW_MAIN, nullptr);
    return o;
}

static void wx_set(lv_obj_t* o, int kind) {
    if ((int)(intptr_t)lv_obj_get_user_data(o) != kind) { lv_obj_set_user_data(o, (void*)(intptr_t)kind); lv_obj_invalidate(o); }
    if (kind == TWX_NONE) lv_obj_add_flag(o, LV_OBJ_FLAG_HIDDEN);
    else                  lv_obj_clear_flag(o, LV_OBJ_FLAG_HIDDEN);
}

// ---- Small icons: alarm clock, Wi-Fi ----
enum { IC_ALARM = 1, IC_ALARM_DIM, IC_WIFI, IC_WIFI_OFF };
#define IC_SIZE 26
static void icon_draw_cb(lv_event_t* e) {
    lv_obj_t* o = (lv_obj_t*)lv_event_get_current_target(e);
    lv_layer_t* l = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    const int x = a.x1, y = a.y1;
    const int kind = (int)(intptr_t)lv_obj_get_user_data(o);
    if (kind == IC_ALARM || kind == IC_ALARM_DIM) {
        const lv_color_t c = kind == IC_ALARM ? THEME_ACCENT : THEME_DIM;
        fill_circle(l, x + 5, y + 5, 4, c);
        fill_circle(l, x + 21, y + 5, 4, c);
        ring_arc(l, x + 13, y + 15, 10, 0, 360, 3, c);
        stroke(l, x + 13, y + 15, x + 13, y + 9, 2, c);
        stroke(l, x + 13, y + 15, x + 17, y + 17, 2, c);
        stroke(l, x + 6, y + 23, x + 4, y + 26, 2, c);
        stroke(l, x + 20, y + 23, x + 22, y + 26, 2, c);
    } else {
        const bool on = kind == IC_WIFI;
        const lv_color_t c = on ? THEME_TEXT : THEME_DIM;
        for (int k = 0; k < 3; k++) ring_arc(l, x + 13, y + 23, 7 + 7 * k, 225, 315, 3, c);
        fill_circle(l, x + 13, y + 22, 3, c);
        if (!on) stroke(l, x + 3, y + 4, x + 23, y + 24, 3, THEME_AMBER);
    }
}

static lv_obj_t* icon(lv_obj_t* parent, int x, int y, int kind) {
    lv_obj_t* o = box(parent, x, y, IC_SIZE, IC_SIZE + 2, 0, THEME_BG);
    lv_obj_set_style_bg_opa(o, LV_OPA_TRANSP, 0);
    lv_obj_set_user_data(o, (void*)(intptr_t)kind);
    lv_obj_add_event_cb(o, icon_draw_cb, LV_EVENT_DRAW_MAIN, nullptr);
    return o;
}

// ---------------------------------------------------------------------------
// Time helpers
// ---------------------------------------------------------------------------

static const char* tz(void) { return home_cfg().tz; }

static void fmt_t(int64_t t, char* b, size_t n) {
    if (!t) { strlcpy(b, "-", n); return; }
    struct tm x;
    trip_localtime((time_t)t, tz(), &x);
    trip_fmt_time12(&x, b, n);
}

// "6:52" without AM/PM (for ranges).
static void fmt_hm(int64_t t, char* b, size_t n) {
    struct tm x;
    trip_localtime((time_t)t, tz(), &x);
    int h = x.tm_hour % 12;
    if (!h) h = 12;
    snprintf(b, n, "%d:%02d", h, x.tm_min);
}

// Local midnight of the day `days` after t's day (epoch).
static int64_t local_midnight(int64_t t, int days) {
    struct tm x;
    trip_localtime((time_t)t, tz(), &x);         // also sets TZ for mktime
    x.tm_mday += days;
    x.tm_hour = x.tm_min = x.tm_sec = 0;
    x.tm_isdst = -1;
    return (int64_t)mktime(&x);
}

static void fmt_day(int64_t t, int days, char* b, size_t n) {
    if (days == 0) { strlcpy(b, "Today", n); return; }
    if (days == 1) { strlcpy(b, "Tomorrow", n); return; }
    struct tm x;
    trip_localtime((time_t)(local_midnight(t, days) + 43200), tz(), &x);
    strftime(b, n, "%a %b %d", &x);
}

static void fmt_age(int64_t at, char* b, size_t n) {
    if (!at || !trip_clock_ok()) { b[0] = '\0'; return; }
    trip_fmt_ago((int64_t)trip_now() - at, b, n);
}

// ---------------------------------------------------------------------------
// Home
// ---------------------------------------------------------------------------

static void build_home(lv_obj_t* scr) {
    pg_home = page(scr);
    h_city = label(pg_home, &f_title, THEME_TEXT, M + 4, 16, 240);
    h_wx = wx_glyph(pg_home, W - TOP_RIGHT_INSET - 44 - 96, 18);
    h_temp = label(pg_home, &f_title, THEME_TEXT, W - TOP_RIGHT_INSET - 92, 16, 92);
    lv_obj_set_style_text_align(h_temp, LV_TEXT_ALIGN_RIGHT, 0);
    h_clock = label(pg_home, &font_trip_clock_120, THEME_TEXT, M, 58);
    h_ampm = label(pg_home, &f_body, THEME_TEXT, 0, 86);
    h_date = label(pg_home, &f_body, THEME_DIM, 0, 122);
    h_wxline = label(pg_home, &f_body, THEME_TEXT, M + 4, 190, W - 2 * M - 8);
    h_tide = panel(pg_home, M, 232, W - 2 * M, 136, ACT_TIDE);
    h_t1 = label(h_tide, &f_body, THEME_ACCENT, 0, 0, W - 2 * M - 2 * PAD_X);
    h_t2 = label(h_tide, &f_body, THEME_TEXT, 0, 38, W - 2 * M - 2 * PAD_X);
    h_t3 = label(h_tide, &f_body, THEME_TEXT, 0, 76, W - 2 * M - 2 * PAD_X);
    // Bottom row: alarm chip (left), Wi-Fi (right): big tap targets.
    h_alarm = panel(pg_home, M, 380, 210, 62, ACT_ALARM);
    h_alarm_ic = icon(h_alarm, 0, 4, IC_ALARM_DIM);
    h_alarm_lbl = label(h_alarm, &f_body, THEME_TEXT, 36, 2, 150);
    h_wifi = panel(pg_home, M + 222, 380, W - 2 * M - 222, 62, ACT_WIFI);
    h_wifi_ic = icon(h_wifi, 0, 4, IC_WIFI_OFF);
    h_wifi_lbl = label(h_wifi, &f_body, THEME_TEXT, 36, 2, W - 2 * M - 222 - 2 * PAD_X - 36);
    h_status = label(pg_home, &font_styrene_20, THEME_DIM, 0, 448, W - 2 * M);
    lv_obj_set_style_text_align(h_status, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_x(h_status, M);
}

// Tide words for Home and the saver: "High 4.6 ft  12:06 PM".
static void tide_evt_line(const HlTideEvt& e, char* b, size_t n) {
    char t[16];
    fmt_t(e.t, t, sizeof(t));
    snprintf(b, n, "%s %.1f ft  %s", e.type == 'H' ? "High" : "Low", e.ft, t);
}

static void refresh_home_clock(void) {
    if (!pg_home) return;
    if (!trip_clock_ok()) {
        lv_label_set_text(h_clock, "--:--");
        lv_label_set_text(h_ampm, "");
        lv_label_set_text(h_date, home_has_networks() ? "getting time" : "no time yet");
        lv_obj_set_x(h_ampm, 300);
        lv_obj_set_x(h_date, 300);
        return;
    }
    struct tm tm;
    trip_localtime(trip_now(), tz(), &tm);
    int h12 = tm.tm_hour % 12;
    if (!h12) h12 = 12;
    char t[8];
    snprintf(t, sizeof(t), "%d:%02d", h12, tm.tm_min);
    lv_label_set_text(h_clock, t);
    lv_point_t sz = {0, 0};
    lv_text_get_size(&sz, t, &font_trip_clock_120, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    const int x = M + sz.x + 14;
    lv_label_set_text(h_ampm, tm.tm_hour < 12 ? "AM" : "PM");
    char d[24];
    strftime(d, sizeof(d), "%a %b ", &tm);
    char dd[28];
    snprintf(dd, sizeof(dd), "%s%d", d, tm.tm_mday);
    lv_label_set_text(h_date, dd);
    lv_obj_set_x(h_ampm, x);
    lv_obj_set_x(h_date, x);
    lv_obj_set_width(h_date, W - M - x);
    lv_label_set_long_mode(h_date, LV_LABEL_LONG_DOT);
}

static void refresh_home(void) {
    if (!pg_home) return;
    char b[96];
    const HomeCfg& c = home_cfg();
    lv_label_set_text(h_city, c.city[0] ? c.city : "Home");
    if (d_city.has) {
        int k = trip_wmo_kind(d_city.code);
        if (!d_city.is_day && (k == TWX_SUN || k == TWX_PARTLY)) k |= WX_NIGHT;
        wx_set(h_wx, k);
        snprintf(b, sizeof(b), "%d\xC2\xB0", (int)lroundf(d_city.temp_f));
        lv_label_set_text(h_temp, b);
        const char* word = "";
        switch (trip_wmo_kind(d_city.code)) {
        case TWX_SUN: word = "Clear"; break;
        case TWX_PARTLY: word = "Partly cloudy"; break;
        case TWX_CLOUD: word = "Cloudy"; break;
        case TWX_FOG: word = "Fog"; break;
        case TWX_RAIN: word = "Rain"; break;
        case TWX_SNOW: word = "Snow"; break;
        case TWX_STORM: word = "Storms"; break;
        default: break;
        }
        if (d_city.has_hilo)
            snprintf(b, sizeof(b), "%s%sH %d\xC2\xB0  L %d\xC2\xB0", word, word[0] ? " - " : "", (int)lroundf(d_city.hi_f),
                     (int)lroundf(d_city.lo_f));
        else
            strlcpy(b, word, sizeof(b));
        lv_label_set_text(h_wxline, b);
    } else {
        wx_set(h_wx, TWX_NONE);
        lv_label_set_text(h_temp, "");
        lv_label_set_text(h_wxline, home_has_networks() ? "Weather: waiting for Wi-Fi" : "Weather after Wi-Fi setup");
    }

    // Tides: rising / falling, the next two turns.
    const int64_t now = trip_clock_ok() ? (int64_t)trip_now() : 0;
    const int i = now ? hl_tide_next(&d_tides, now) : -1;
    if (i >= 0) {
        float lvl;
        const bool rising = d_tides.hilo[i].type == 'H';
        if (hl_tide_level(&d_tides, now, &lvl)) snprintf(b, sizeof(b), "Tide %s - %.1f ft now", rising ? "rising" : "falling", lvl);
        else snprintf(b, sizeof(b), "Tide %s", rising ? "rising" : "falling");
        lv_label_set_text(h_t1, b);
        tide_evt_line(d_tides.hilo[i], b, sizeof(b));
        lv_label_set_text(h_t2, b);
        if (i + 1 < d_tides.n_hilo) { tide_evt_line(d_tides.hilo[i + 1], b, sizeof(b)); lv_label_set_text(h_t3, b); }
        else lv_label_set_text(h_t3, "");
    } else {
        lv_label_set_text(h_t1, "Tides");
        lv_label_set_text(h_t2, !now ? "Waiting for the time" : "No tide data yet");
        lv_label_set_text(h_t3, home_has_networks() ? "Needs Wi-Fi once a week" : "Set up Wi-Fi first");
    }

    // Alarm chip
    const int64_t at = trip_next_alarm_at();
    if (at) {
        fmt_t(at, b, sizeof(b));
        lv_label_set_text(h_alarm_lbl, b);
        lv_obj_set_style_text_color(h_alarm_lbl, THEME_TEXT, 0);
        lv_obj_set_user_data(h_alarm_ic, (void*)(intptr_t)IC_ALARM);
    } else {
        lv_label_set_text(h_alarm_lbl, "Set alarm");
        lv_obj_set_style_text_color(h_alarm_lbl, THEME_DIM, 0);
        lv_obj_set_user_data(h_alarm_ic, (void*)(intptr_t)IC_ALARM_DIM);
    }
    lv_obj_invalidate(h_alarm_ic);

    // Wi-Fi
    const bool on = home_net_connected();
    const char* w;
    if (home_portal_active())        w = "Setup on";
    else if (on)                     w = home_net_ssid();
    else if (!home_has_networks())   w = "Set up Wi-Fi";
    else                             w = "Offline";
    lv_label_set_text(h_wifi_lbl, w);
    lv_obj_set_style_text_color(h_wifi_lbl, on ? THEME_TEXT : THEME_AMBER, 0);
    lv_obj_set_user_data(h_wifi_ic, (void*)(intptr_t)(on ? IC_WIFI : IC_WIFI_OFF));
    lv_obj_invalidate(h_wifi_ic);

    // Status line
    char age[24];
    fmt_age(d_city.at, age, sizeof(age));
    if (s_joining[0] && !on && millis() - s_joining_ms < 60000) snprintf(b, sizeof(b), "Joining %s...", s_joining);
    else if (!home_has_networks())    strlcpy(b, "Tap Set up Wi-Fi, or hold PWR 3 s", sizeof(b));
    else if (d_city.has && age[0])    snprintf(b, sizeof(b), "Weather updated %s", age);
    else                              strlcpy(b, "Swipe for tides, fishing and Clawd", sizeof(b));
    lv_label_set_text(h_status, b);
    refresh_home_clock();
}

// ---------------------------------------------------------------------------
// Tides
// ---------------------------------------------------------------------------
#define CH_X 20
#define CH_Y 70
#define CH_W 440
#define CH_H 200
#define CH_PTS 111                       // one point every 4 px
static int16_t ch_y[CH_PTS];             // -1 = no data there
static int64_t ch_t0 = 0;                // the day shown (local midnight)
static float   ch_min = 0, ch_max = 6;
static int16_t ch_now_x = -1;
struct ChMark { int16_t x, y; char type; char t[12]; };
static ChMark  ch_mark[6];
static int     ch_marks = 0;

static int ch_px_y(float ft) {
    const float span = ch_max - ch_min > 0.5f ? ch_max - ch_min : 0.5f;
    return CH_Y + CH_H - 30 - (int)lroundf((ft - ch_min) / span * (CH_H - 66));
}

static void chart_prepare(void) {
    ch_t0 = local_midnight((int64_t)trip_now(), tide_day);
    ch_min = 99; ch_max = -99;
    float lv[CH_PTS];
    bool any = false;
    for (int k = 0; k < CH_PTS; k++) {
        const int64_t t = ch_t0 + (int64_t)k * 86400 / (CH_PTS - 1);
        if (hl_tide_level(&d_tides, t, &lv[k])) {
            any = true;
            if (lv[k] < ch_min) ch_min = lv[k];
            if (lv[k] > ch_max) ch_max = lv[k];
        } else lv[k] = NAN;
    }
    if (!any) { ch_min = 0; ch_max = 6; }
    for (int k = 0; k < CH_PTS; k++) ch_y[k] = isnan(lv[k]) ? -1 : (int16_t)ch_px_y(lv[k]);
    const int64_t now = (int64_t)trip_now();
    ch_now_x = (now >= ch_t0 && now < ch_t0 + 86400) ? (int16_t)(CH_X + (now - ch_t0) * CH_W / 86400) : -1;
    ch_marks = 0;
    for (int i = 0; i < d_tides.n_hilo && ch_marks < 6; i++) {
        const HlTideEvt& e = d_tides.hilo[i];
        if (e.t < ch_t0 || e.t >= ch_t0 + 86400) continue;
        ChMark& m = ch_mark[ch_marks++];
        m.x = (int16_t)(CH_X + (e.t - ch_t0) * CH_W / 86400);
        m.y = (int16_t)ch_px_y(e.ft);
        m.type = e.type;
        fmt_hm(e.t, m.t, sizeof(m.t));
    }
}

static void chart_draw_cb(lv_event_t* e) {
    lv_layer_t* l = lv_event_get_layer(e);
    const lv_color_t WATER = lv_color_hex(0x2B5F8A), LINE = lv_color_hex(0x7FC4F5), GRID = lv_color_hex(0x3a3a37);
    // Hour grid: 6 AM, noon, 6 PM.
    static const char* const HL[3] = {"6a", "noon", "6p"};
    for (int k = 1; k <= 3; k++) {
        const int x = CH_X + k * CH_W / 4;
        stroke(l, x, CH_Y + 8, x, CH_Y + CH_H - 30, 1, GRID);
        text_at(l, &font_styrene_20, THEME_DIM, x - (k == 2 ? 22 : 10), CH_Y + CH_H - 26, HL[k - 1]);
    }
    // Water under the curve, then the curve.
    for (int k = 0; k + 1 < CH_PTS; k++) {
        if (ch_y[k] < 0 || ch_y[k + 1] < 0) continue;
        const int x = CH_X + k * 4;
        const int y = ch_y[k] < ch_y[k + 1] ? ch_y[k] : ch_y[k + 1];
        fill_rect(l, x, y + 2, x + 3, CH_Y + CH_H - 30, 0, WATER);
    }
    for (int k = 0; k + 1 < CH_PTS; k++)
        if (ch_y[k] >= 0 && ch_y[k + 1] >= 0) stroke(l, CH_X + k * 4, ch_y[k], CH_X + (k + 1) * 4, ch_y[k + 1], 4, LINE);
    // Highs / lows with their times.
    for (int i = 0; i < ch_marks; i++) {
        const ChMark& m = ch_mark[i];
        fill_circle(l, m.x, m.y, 6, THEME_TEXT);
        int tx = m.x - 28;
        if (tx < CH_X) tx = CH_X;
        if (tx > CH_X + CH_W - 64) tx = CH_X + CH_W - 64;
        text_at(l, &font_styrene_20, THEME_TEXT, tx, m.type == 'H' ? m.y - 30 : m.y + 8, m.t);
    }
    if (ch_now_x >= 0) {
        stroke(l, ch_now_x, CH_Y + 4, ch_now_x, CH_Y + CH_H - 30, 3, THEME_ACCENT);
        float lvl;
        if (hl_tide_level(&d_tides, (int64_t)trip_now(), &lvl)) fill_circle(l, ch_now_x, ch_px_y(lvl), 7, THEME_ACCENT);
    }
}

static void build_tides(lv_obj_t* scr) {
    pg_tides = page(scr);
    t_title = label(pg_tides, &f_title, THEME_TEXT, M + 4, 16, W - 2 * M - TOP_RIGHT_INSET + M);
    t_sub = label(pg_tides, &f_small, THEME_DIM, M + 4, 0, W - 2 * M);
    lv_obj_set_y(t_sub, CH_Y + CH_H + 2);
    t_chart = box(pg_tides, 0, 0, W, H, 0, THEME_BG);    // full page: the draw callback uses screen coords
    lv_obj_set_style_bg_opa(t_chart, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(t_chart, chart_draw_cb, LV_EVENT_DRAW_MAIN, nullptr);
    lv_obj_add_flag(t_chart, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_user_data(t_chart, (void*)(intptr_t)ACT_CHART);
    for (int i = 0; i < 4; i++) t_rows[i] = label(pg_tides, &f_body, THEME_TEXT, M + 4, 304 + i * 36, W - 2 * M - 8);
    t_hint = label(pg_tides, &font_styrene_20, THEME_DIM, M, 450, W - 2 * M);
    lv_obj_set_style_text_align(t_hint, LV_TEXT_ALIGN_CENTER, 0);
}

static void refresh_tides(void) {
    if (!pg_tides) return;
    char b[96], day[24];
    if (!trip_clock_ok()) {
        lv_label_set_text(t_title, "Tides");
        lv_label_set_text(t_rows[0], "Waiting for the time...");
        for (int i = 1; i < 4; i++) lv_label_set_text(t_rows[i], "");
        return;
    }
    const int64_t now = (int64_t)trip_now();
    fmt_day(now, tide_day, day, sizeof(day));
    snprintf(b, sizeof(b), "Tides - %s", day);
    lv_label_set_text(t_title, b);
    chart_prepare();
    lv_obj_invalidate(t_chart);
    snprintf(b, sizeof(b), "%s (NOAA %s)", d_tides.n_hilo ? "Pillar Point" : "", d_tides.station);
    if (!strcmp(d_tides.station, "9414131")) lv_label_set_text(t_sub, "Pillar Point, Half Moon Bay");
    else if (d_tides.station[0]) { snprintf(b, sizeof(b), "NOAA station %s", d_tides.station); lv_label_set_text(t_sub, b); }
    else lv_label_set_text(t_sub, "");
    int r = 0;
    for (int i = 0; i < d_tides.n_hilo && r < 4; i++) {
        const HlTideEvt& e = d_tides.hilo[i];
        if (e.t < ch_t0 || e.t >= ch_t0 + 86400) continue;
        char t[16];
        fmt_t(e.t, t, sizeof(t));
        snprintf(b, sizeof(b), "%s  %s  %.1f ft", e.type == 'H' ? "High" : "Low ", t, e.ft);
        lv_label_set_text(t_rows[r], b);
        lv_obj_set_style_text_color(t_rows[r], e.t < now ? THEME_DIM : THEME_TEXT, 0);
        r++;
    }
    if (!r) lv_label_set_text(t_rows[r++], d_tides.n_hilo ? "Not saved for this day" : "No tide data yet - needs Wi-Fi");
    for (; r < 4; r++) lv_label_set_text(t_rows[r], "");
    const int64_t until = hl_tide_until(&d_tides);
    const int days_left = until > now ? (int)((until - now) / 86400) : 0;
    snprintf(b, sizeof(b), "Tap: next day - saved for %d more day%s", days_left, days_left == 1 ? "" : "s");
    lv_label_set_text(t_hint, d_tides.n_hilo ? b : "Swipe left / right for other pages");
}

// ---------------------------------------------------------------------------
// Fishing
// ---------------------------------------------------------------------------

static void build_fish(lv_obj_t* scr) {
    pg_fish = page(scr);
    f_title_l = label(pg_fish, &f_title, THEME_TEXT, M + 4, 16, W - 2 * M - TOP_RIGHT_INSET + M);
    const int cw = W - 2 * M - 2 * PAD_X;
    lv_obj_t* p1 = panel(pg_fish, M, 64, W - 2 * M, 118, ACT_NONE);
    lv_obj_t* p2 = panel(pg_fish, M, 188, W - 2 * M, 118, ACT_NONE);
    lv_obj_t* p3 = panel(pg_fish, M, 312, W - 2 * M, 118, ACT_NONE);
    for (int i = 0; i < 3; i++) {
        f_sea[i] = label(p1, &f_small, THEME_TEXT, 0, i * 31, cw);
        f_sky[i] = label(p2, &f_small, THEME_TEXT, 0, i * 31, cw);
        f_bite[i] = label(p3, &f_small, THEME_TEXT, 0, i * 31, cw);
    }
    f_hint = label(pg_fish, &font_styrene_20, THEME_DIM, M, 440, W - 2 * M);
    lv_obj_set_style_text_align(f_hint, LV_TEXT_ALIGN_CENTER, 0);
}

static void refresh_fish(void) {
    if (!pg_fish) return;
    const HomeCfg& c = home_cfg();
    char b[96], x[16], y[16];
    lv_label_set_text(f_title_l, c.spot[0] ? c.spot : "Fishing");
    // Sea
    if (d_marine.has) {
        snprintf(b, sizeof(b), "Waves %.1f ft, %.0f s from %s", d_marine.wave_ft, d_marine.wave_s, hl_compass(d_marine.wave_dir));
        lv_label_set_text(f_sea[0], b);
    } else lv_label_set_text(f_sea[0], "Waves: no data yet");
    if (d_spot.has) {
        if (d_spot.gust_mph > d_spot.wind_mph + 3)
            snprintf(b, sizeof(b), "Wind %.0f mph %s, gusts %.0f", d_spot.wind_mph, hl_compass(d_spot.wind_dir), d_spot.gust_mph);
        else
            snprintf(b, sizeof(b), "Wind %.0f mph %s", d_spot.wind_mph, hl_compass(d_spot.wind_dir));
        lv_label_set_text(f_sea[1], b);
    } else lv_label_set_text(f_sea[1], "Wind: no data yet");
    if (d_water.has)              snprintf(b, sizeof(b), "Water %.0f\xC2\xB0" "F (%s)", d_water.f,
                                           !strcmp(c.met, "9415020") ? "Pt Reyes" : !strcmp(c.met, "9414290") ? "SF" : "gauge");
    else if (d_marine.has_sst)    snprintf(b, sizeof(b), "Water about %.0f\xC2\xB0" "F (model)", d_marine.sst_f);
    else                          strlcpy(b, "Water temp: no data yet", sizeof(b));
    lv_label_set_text(f_sea[2], b);

    if (!trip_clock_ok()) {
        for (int i = 0; i < 3; i++) { lv_label_set_text(f_sky[i], i ? "" : "Waiting for the time..."); lv_label_set_text(f_bite[i], ""); }
        return;
    }
    // Sun and moon (computed here, no network needed)
    const int64_t now = (int64_t)trip_now();
    const int64_t day0 = local_midnight(now, 0);
    HlSunDay s;
    hl_sun_day(day0, c.slat, c.slon, &s);
    fmt_hm(s.first_light, x, sizeof(x));
    fmt_t(s.rise, y, sizeof(y));
    snprintf(b, sizeof(b), "First light %s  Sunrise %s", x, y);
    lv_label_set_text(f_sky[0], b);
    fmt_t(s.set, x, sizeof(x));
    fmt_hm(s.last_light, y, sizeof(y));
    snprintf(b, sizeof(b), "Sunset %s  Dark %s", x, y);
    lv_label_set_text(f_sky[1], b);
    HlMoonPhase ph;
    hl_moon_phase(now, &ph);
    snprintf(b, sizeof(b), "Moon: %s, %d%%", ph.name, (int)lroundf(ph.illum * 100));
    lv_label_set_text(f_sky[2], b);

    // Bite times (solunar): the current / next three periods, today then tomorrow.
    HlPeriod list[HL_SOL_MAX * 2];
    int n = 0;
    for (int d = 0; d < 2; d++) {
        HlSolunar so;
        hl_solunar(local_midnight(now, d), c.slat, c.slon, &so);
        for (int i = 0; i < so.n; i++) if (so.p[i].to > now) list[n++] = so.p[i];
    }
    for (int i = 0; i < 3; i++) {
        if (i >= n) { lv_label_set_text(f_bite[i], ""); continue; }
        const HlPeriod& p = list[i];
        fmt_hm(p.from, x, sizeof(x));
        fmt_t(p.to, y, sizeof(y));
        const bool on = p.from <= now;
        const bool tmrw = p.from >= local_midnight(now, 1);
        snprintf(b, sizeof(b), "%s%s %s-%s%s", on ? "NOW " : "", p.major ? "Best bite" : "Good bite", x, y,
                 tmrw ? " tmrw" : "");
        lv_label_set_text(f_bite[i], b);
        lv_obj_set_style_text_color(f_bite[i], on ? THEME_ACCENT : (p.major ? THEME_TEXT : THEME_DIM), 0);
    }
    char age[24];
    fmt_age(d_marine.at, age, sizeof(age));
    if (age[0]) snprintf(b, sizeof(b), "Waves updated %s", age);
    else strlcpy(b, "Bite times come from the moon", sizeof(b));
    lv_label_set_text(f_hint, b);
}

// ---------------------------------------------------------------------------
// Setup
// ---------------------------------------------------------------------------
#define QR_PX 216
#define QR_Y  60

static void qr_draw_cb(lv_event_t* e) {
    if (!qr_ok) return;
    lv_layer_t* l = lv_event_get_layer(e);
    lv_obj_t* o = (lv_obj_t*)lv_event_get_current_target(e);
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    const int n = qrcodegen_getSize(qr_buf);
    const int quiet = 3;
    const int cell = QR_PX / (n + 2 * quiet);
    const int side = cell * (n + 2 * quiet);
    const int x0 = a.x1 + (QR_PX - side) / 2, y0 = a.y1 + (QR_PX - side) / 2;
    fill_rect(l, x0, y0, x0 + side - 1, y0 + side - 1, 6, lv_color_hex(0xFFFFFF));
    for (int y = 0; y < n; y++) {
        int run = -1;
        for (int x = 0; x <= n; x++) {
            const bool dark = x < n && qrcodegen_getModule(qr_buf, x, y);
            if (dark && run < 0) run = x;
            if (!dark && run >= 0) {
                fill_rect(l, x0 + (quiet + run) * cell, y0 + (quiet + y) * cell, x0 + (quiet + x) * cell - 1,
                          y0 + (quiet + y + 1) * cell - 1, 0, lv_color_hex(0x000000));
                run = -1;
            }
        }
    }
}

static void build_setup(lv_obj_t* scr) {
    pg_setup = page(scr);
    s_title = label(pg_setup, &f_title, THEME_TEXT, M + 4, 12, W - 2 * M - TOP_RIGHT_INSET + M);
    s_qr = box(pg_setup, (W - QR_PX) / 2, QR_Y, QR_PX, QR_PX, 0, THEME_BG);
    lv_obj_set_style_bg_opa(s_qr, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(s_qr, qr_draw_cb, LV_EVENT_DRAW_MAIN, nullptr);
    s_steps = label(pg_setup, &f_small, THEME_TEXT, M + 4, QR_Y + QR_PX + 6, W - 2 * M - 8, 3 * 32);
    lv_label_set_long_mode(s_steps, LV_LABEL_LONG_WRAP);
    s_foot = label(pg_setup, &font_styrene_20, THEME_DIM, M, 0, W - 2 * M, 48);
    lv_label_set_long_mode(s_foot, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(s_foot, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_y(s_foot, 424);
    char data[64];
    hl_wifi_qr(HOME_AP_SSID, data, sizeof(data));
    static uint8_t tmp[qrcodegen_BUFFER_LEN_FOR_VERSION(5)];
    qr_ok = qrcodegen_encodeText(data, tmp, qr_buf, qrcodegen_Ecc_MEDIUM, 1, 5, qrcodegen_Mask_AUTO, true);
}

static void refresh_setup(void) {
    if (!pg_setup) return;
    const bool none = !home_has_networks();
    if (!home_portal_active()) {
        lv_label_set_text(s_title, s_joining[0] ? "Saved!" : "Wi-Fi setup");
        lv_obj_add_flag(s_qr, LV_OBJ_FLAG_HIDDEN);
        char b[120];
        if (s_joining[0]) snprintf(b, sizeof(b), "Joining %s...\n%s", s_joining, home_net_connected() ? "Connected!" : "");
        else strlcpy(b, "Setup is closed.\nHold PWR 3 s to open it again.", sizeof(b));
        lv_label_set_text(s_steps, b);
        lv_obj_set_y(s_steps, 120);
        lv_label_set_text(s_foot, "");
        return;
    }
    lv_obj_set_y(s_steps, QR_Y + QR_PX + 6);
    lv_obj_clear_flag(s_qr, LV_OBJ_FLAG_HIDDEN);
    lv_label_set_text(s_title, none ? "Hi! Set me up" : "Wi-Fi setup");
    if (home_portal_clients() > 0)
        lv_label_set_text(s_steps, "Phone connected!\nFollow the page on the phone: pick your Wi-Fi, type the password, tap Save.");
    else
        lv_label_set_text(s_steps, "1. Camera at the code, tap Join\n2. Pick your Wi-Fi on the page\n3. Type the password, tap Save");
    lv_label_set_text(s_foot, none ? "Or: Settings > Wi-Fi > Clawd-Setup"
                                   : "Or join Clawd-Setup - PWR closes");
}

void home_ui_setup_state(void) {
    char ssid[33];
    if (home_portal_saved(ssid, sizeof(ssid))) { strlcpy(s_joining, ssid, sizeof(s_joining)); s_joining_ms = millis(); }
    if (home_portal_active() && shown != SCREEN_HOME_SETUP && !trip_wake_ringing()) {
        idle_note_activity();
        ui_show_screen(SCREEN_HOME_SETUP);
    }
    refresh_setup();
    refresh_home();
}

// ---------------------------------------------------------------------------
// Clawd alarm editor (from the trip alarm editor, Clawd mode only)
// ---------------------------------------------------------------------------
#define AL_BTN_Y 398
#define AL_BTN_H 66
#define AL_BTN_W ((W - 2 * M - 12) / 2)

static void refresh_editor(void) {
    if (!ed_view) return;
    int h12 = ed_h % 12;
    if (!h12) h12 = 12;
    lv_label_set_text_fmt(ed_hlbl, "%d", h12);
    lv_label_set_text_fmt(ed_mlbl, "%02d", ed_m);
    lv_label_set_text(ed_ampm_lbl, ed_h < 12 ? "AM" : "PM");
    lv_obj_set_style_border_width(ed_hbox, ed_field == 0 ? 4 : 0, 0);
    lv_obj_set_style_border_width(ed_mbox, ed_field == 1 ? 4 : 0, 0);
}

static void build_alset(lv_obj_t* scr) {
    pg_alset = page(scr);
    ed_view = box(pg_alset, 0, 0, W, H, 0, THEME_BG);
    lv_obj_set_style_bg_opa(ed_view, LV_OPA_TRANSP, 0);
    ed_title = label(ed_view, &f_title, THEME_TEXT, M + 4, 18, W - 2 * M - 64);
    lv_label_set_text(ed_title, "Clawd alarm");
    ed_hbox = button(ed_view, 16, 62, 160, 104, ACT_ED_HOUR, THEME_PANEL);
    ed_hlbl = lv_label_create(ed_hbox);
    lv_obj_set_style_text_font(ed_hlbl, &font_trip_clock_120, 0);
    lv_obj_set_style_text_color(ed_hlbl, THEME_TEXT, 0);
    lv_obj_align(ed_hlbl, LV_ALIGN_RIGHT_MID, -8, 0);
    lv_obj_t* colon = label(ed_view, &font_trip_clock_120, THEME_TEXT, 178, 70);
    lv_label_set_text(colon, ":");
    ed_mbox = button(ed_view, 212, 62, 160, 104, ACT_ED_MIN, THEME_PANEL);
    ed_mlbl = lv_label_create(ed_mbox);
    lv_obj_set_style_text_font(ed_mlbl, &font_trip_clock_120, 0);
    lv_obj_set_style_text_color(ed_mlbl, THEME_TEXT, 0);
    lv_obj_align(ed_mlbl, LV_ALIGN_LEFT_MID, 8, 0);
    for (lv_obj_t* b : {ed_hbox, ed_mbox}) {
        lv_obj_set_style_border_color(b, THEME_ACCENT, 0);
        lv_obj_set_style_border_width(b, 0, 0);
    }
    lv_obj_t* ampm = button(ed_view, 384, 62, W - 16 - 384, 104, ACT_ED_AMPM, THEME_PANEL);
    ed_ampm_lbl = button_label(ampm, &f_title, "AM", THEME_TEXT);
    struct { int x, act; const char* t; } steps[] = {
        {16, ACT_ED_HDN, "-"}, {100, ACT_ED_HUP, "+"}, {212, ACT_ED_MDN, "-"}, {296, ACT_ED_MUP, "+"}};
    for (auto& s : steps) {
        lv_obj_t* b = button(ed_view, s.x, 176, 76, 150, s.act, THEME_PANEL);
        button_label(b, &font_tiempos_56, s.t, THEME_TEXT);
    }
    lv_obj_t* hint = label(ed_view, &f_small, THEME_DIM, 0, 0, W - 2 * M);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(hint, "Rings once, then clears itself");
    lv_obj_align(hint, LV_ALIGN_TOP_MID, 0, 350);
    lv_obj_t* save = button(ed_view, M, AL_BTN_Y, AL_BTN_W, AL_BTN_H, ACT_ED_SAVE, THEME_ACCENT);
    button_label(save, &f_body, "Save", THEME_TEXT);
    ed_del = button(ed_view, M + AL_BTN_W + 12, AL_BTN_Y, AL_BTN_W, AL_BTN_H, ACT_ED_DELETE, THEME_PANEL);
    ed_del_lbl = button_label(ed_del, &f_body, "Cancel", THEME_TEXT);
}

static void open_editor(void) {
    int h = 7, m = 0;
    const bool set = trip_wake_get(&h, &m);
    ed_h = h; ed_m = m; ed_field = 0;
    lv_label_set_text(ed_del_lbl, set ? "Clear" : "Cancel");
    lv_obj_set_style_bg_color(ed_del, set ? THEME_RED : THEME_PANEL, 0);
    ed_open = true;
    refresh_editor();
}

static void ed_step(int field, int d) {
    if (field == 0) ed_h = (ed_h + d + 24) % 24;
    else            ed_m = (ed_m + d + 60) % 60;
    ed_field = field;
    refresh_editor();
}

static void alset_click(int act) {
    switch (act) {
    case ACT_ED_HOUR: ed_field = 0; refresh_editor(); break;
    case ACT_ED_MIN:  ed_field = 1; refresh_editor(); break;
    case ACT_ED_AMPM: ed_h = (ed_h + 12) % 24; refresh_editor(); break;
    case ACT_ED_HDN:  ed_step(0, -1); break;
    case ACT_ED_HUP:  ed_step(0, +1); break;
    case ACT_ED_MDN:  ed_step(1, -1); break;
    case ACT_ED_MUP:  ed_step(1, +1); break;
    case ACT_ED_SAVE: trip_wake_set(ed_h, ed_m); ui_show_screen(SCREEN_TRIP_WAKE); break;
    case ACT_ED_DELETE: trip_wake_clear(); ui_show_screen(SCREEN_TRIP_WAKE); break;
    default: break;
    }
}

static void alset_repeat(int act) {
    switch (act) {
    case ACT_ED_HDN: ed_step(0, -1); break;
    case ACT_ED_HUP: ed_step(0, +1); break;
    case ACT_ED_MDN: ed_step(1, -(ed_m % 5 ? ed_m % 5 : 5)); break;
    case ACT_ED_MUP: ed_step(1, 5 - ed_m % 5); break;
    default: break;
    }
}

bool home_ui_edit_key(int dir) {
    if (shown != SCREEN_TRIP_ALARMSET || !ed_open) return false;
    ed_step(ed_field, dir);
    return true;
}

bool home_ui_edit_back(void) {
    if (shown != SCREEN_TRIP_ALARMSET) return false;
    ui_show_screen(SCREEN_TRIP_WAKE);
    return true;
}

// ---------------------------------------------------------------------------
// Screensaver clock
// ---------------------------------------------------------------------------

static void build_saver(lv_obj_t* scr) {
    pg_saver = page(scr);
    sv_box = box(pg_saver, 0, 0, SV_W, SV_H, 0, THEME_BG);
    lv_obj_set_style_bg_opa(sv_box, LV_OPA_TRANSP, 0);
    sv_time = label(sv_box, &font_trip_clock_120, THEME_DIM, 0, 0);
    sv_ampm = label(sv_box, &f_small, THEME_DIM, 0, 58);
    sv_line1 = label(sv_box, &f_small, THEME_DIM, 0, 97, SV_W);
    sv_line2 = label(sv_box, &f_small, THEME_DIM, 0, 126, SV_W);
}

static void refresh_saver(void) {
    const lv_color_t c1 = sv_deep ? lv_color_hex(0x2A2A28) : lv_color_hex(0x8A8984);
    const lv_color_t c2 = sv_deep ? lv_color_hex(0x1E1E1D) : lv_color_hex(0x5E5D59);
    lv_obj_set_style_text_color(sv_time, c1, 0);
    lv_obj_set_style_text_color(sv_ampm, c2, 0);
    lv_obj_set_style_text_color(sv_line1, c2, 0);
    lv_obj_set_style_text_color(sv_line2, c2, 0);
    const char* city = home_cfg().city;
    if (!trip_clock_ok()) {
        lv_label_set_text(sv_time, "--:--");
        lv_label_set_text(sv_ampm, "");
        lv_label_set_text(sv_line1, city);
        lv_label_set_text(sv_line2, "");
        return;
    }
    const time_t now = trip_now();
    struct tm tm;
    trip_localtime(now, tz(), &tm);
    int h12 = tm.tm_hour % 12;
    if (!h12) h12 = 12;
    char t[8], b[96], wm[16];
    snprintf(t, sizeof(t), "%d:%02d", h12, tm.tm_min);
    lv_label_set_text(sv_time, t);
    lv_label_set_text(sv_ampm, tm.tm_hour < 12 ? "AM" : "PM");
    lv_point_t sz = {0, 0};
    lv_text_get_size(&sz, t, &font_trip_clock_120, 0, 0, LV_COORD_MAX, LV_TEXT_FLAG_NONE);
    lv_obj_set_x(sv_ampm, sz.x + 10);
    strftime(wm, sizeof(wm), "%a %b", &tm);
    snprintf(b, sizeof(b), "%s - %s %d", city, wm, tm.tm_mday);
    lv_label_set_text(sv_line1, b);
    const int i = hl_tide_next(&d_tides, (int64_t)now);
    if (i >= 0) { tide_evt_line(d_tides.hilo[i], b, sizeof(b)); lv_label_set_text(sv_line2, b); }
    else lv_label_set_text(sv_line2, "");
}

void trip_ui_saver_place(int x, int y, bool deep) {
    if (!sv_box) return;
    lv_obj_set_pos(sv_box, x, y);
    if (deep != sv_deep) { sv_deep = deep; refresh_saver(); }
}

PixRect trip_ui_saver_box(void) {
    if (!sv_box) return PixRect{0, 0, 0, 0};
    return PixRect{(int16_t)lv_obj_get_x(sv_box), (int16_t)lv_obj_get_y(sv_box), SV_W, SV_H};
}

// ---------------------------------------------------------------------------
// "Rick says hi" note: a full-screen overlay on the top layer that takes over
// any page until a tap (or PWR). The pages that paint the panel directly
// (Face, Clawd alarm, Sid) stop while it is up (trip_ui_banner_visible), a
// running game pauses, the screensaver ends.
// ---------------------------------------------------------------------------
static lv_obj_t *nt_ov = nullptr, *nt_clawd, *nt_from, *nt_text;
static HomeNote  nt_cur;
static bool      nt_on = false, nt_arms = false;
static uint32_t  nt_ms = 0;
#define NT_S 6                                   // Clawd scale: 90 x 78
#define NT_TOP 176
#define NT_BOT 432

static lv_color_t c565(uint16_t c) {
    return lv_color_make((uint8_t)(((c >> 11) & 0x1F) << 3), (uint8_t)(((c >> 5) & 0x3F) << 2), (uint8_t)((c & 0x1F) << 3));
}

static void nt_clawd_cb(lv_event_t* e) {
    lv_obj_t* o = (lv_obj_t*)lv_event_get_current_target(e);
    lv_layer_t* l = lv_event_get_layer(e);
    lv_area_t a;
    lv_obj_get_coords(o, &a);
    const PixArt& art = nt_arms ? CLAWD_B : CLAWD_A;
    for (int y = 0; y < art.h; y++) {
        int x = 0;
        while (x < art.w) {
            const char ch = art.px[y * art.w + x];
            if (ch == '.') { x++; continue; }
            int x2 = x;
            while (x2 + 1 < art.w && art.px[y * art.w + x2 + 1] == ch) x2++;
            fill_rect(l, a.x1 + x * NT_S, a.y1 + y * NT_S, a.x1 + (x2 + 1) * NT_S - 1, a.y1 + (y + 1) * NT_S - 1, 0,
                      c565(CLAWD_PAL[ch - '0']));
            x = x2 + 1;
        }
    }
}

static void nt_event_cb(lv_event_t* e) {
    if (lv_event_get_code(e) == LV_EVENT_SHORT_CLICKED) home_ui_note_dismiss();
}

static void nt_build(void) {
    lv_obj_t* ov = lv_obj_create(lv_layer_top());
    nt_ov = ov;
    lv_obj_set_size(ov, W, H);
    lv_obj_set_pos(ov, 0, 0);
    lv_obj_set_style_bg_color(ov, THEME_BG, 0);
    lv_obj_set_style_bg_opa(ov, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(ov, 0, 0);
    lv_obj_set_style_radius(ov, 0, 0);
    lv_obj_set_style_pad_all(ov, 0, 0);
    lv_obj_clear_flag(ov, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_add_flag(ov, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_event_cb(ov, nt_event_cb, LV_EVENT_SHORT_CLICKED, nullptr);
    nt_clawd = box(ov, (W - 15 * NT_S) / 2, 22, 15 * NT_S, 13 * NT_S, 0, THEME_BG);
    lv_obj_set_style_bg_opa(nt_clawd, LV_OPA_TRANSP, 0);
    lv_obj_add_event_cb(nt_clawd, nt_clawd_cb, LV_EVENT_DRAW_MAIN, nullptr);
    nt_from = label(ov, &f_title, THEME_ACCENT, M, 118, W - 2 * M);
    lv_obj_set_style_text_align(nt_from, LV_TEXT_ALIGN_CENTER, 0);
    nt_text = label(ov, &f_body, THEME_TEXT, M, NT_TOP, W - 2 * M);
    lv_label_set_long_mode(nt_text, LV_LABEL_LONG_WRAP);
    lv_obj_set_height(nt_text, LV_SIZE_CONTENT);
    lv_obj_set_style_text_align(nt_text, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_t* hint = label(ov, &font_styrene_20, THEME_DIM, M, 448, W - 2 * M);
    lv_obj_set_style_text_align(hint, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(hint, "Tap to close");
}

void home_ui_note_show(const HomeNote& n) {
    if (!pg_home) return;
    nt_cur = n;
    idle_note_activity();                         // lights the panel
    const screen_t cur = ui_get_current_screen();
    if (cur == SCREEN_TRIP_SAVER) trip_saver_wake_press();   // back to the page it covered
    else if (cur == SCREEN_SPLASH) ui_show_screen(SCREEN_TRIP_HOME);
    if (shown == SCREEN_TRIP_GAME) trip_game_pause();
    if (!nt_ov) nt_build();
    char b[48];
    snprintf(b, sizeof(b), "%s says:", n.from[0] ? n.from : "Rick");
    lv_label_set_text(nt_from, b);
    lv_label_set_text(nt_text, n.text);
    // The largest font the text fits in.
    const lv_font_t* fonts[4] = {&f_big, &f_title, &f_body, &f_small};
    const lv_font_t* pick = &f_small;
    int h = 0;
    for (const lv_font_t* f : fonts) {
        lv_point_t sz;
        lv_text_get_size(&sz, n.text, f, 0, 0, W - 2 * M, LV_TEXT_FLAG_NONE);
        h = sz.y;
        if (sz.y <= NT_BOT - NT_TOP) { pick = f; break; }
    }
    lv_obj_set_style_text_font(nt_text, pick, 0);
    lv_obj_set_y(nt_text, NT_TOP + (h < NT_BOT - NT_TOP ? (NT_BOT - NT_TOP - h) / 2 : 0));
    lv_obj_move_foreground(nt_ov);
    nt_on = true;
    nt_ms = millis();
    chime_play_cue(CHIME_CUE_FACE_GIGGLE);
    Serial.printf("note: shown (%u chars)\n", (unsigned)strlen(n.text));
}

bool home_ui_note_up(void) { return nt_on; }

void home_ui_note_dismiss(void) {
    if (!nt_on) return;
    nt_on = false;
    if (strncmp(nt_cur.id, "test-", 5) != 0) home_net_note_seen(nt_cur.id);   // a serial test note leaves no trace
    if (nt_ov) { lv_obj_delete(nt_ov); nt_ov = nullptr; }
    memset(&nt_cur, 0, sizeof(nt_cur));
    idle_note_activity();
    ui_show_screen(ui_get_current_screen());      // repaint the page (Face / game / Clawds draw straight to the panel)
    Serial.println("note: dismissed");
}

static void note_tick(void) {
    if (!nt_on) return;
    trip_saver_note_activity();                   // no screensaver on top of a note
    if (millis() - nt_ms < 380) return;
    nt_ms = millis();
    nt_arms = !nt_arms;                           // a happy little bounce
    lv_obj_set_y(nt_clawd, nt_arms ? 12 : 22);
    lv_obj_invalidate(nt_clawd);
}

bool trip_ui_banner_visible(void) { return nt_on; }

// ---------------------------------------------------------------------------
// Events
// ---------------------------------------------------------------------------

static lv_dir_t gesture_dir(void) {
    lv_indev_t* indev = lv_indev_active();
    const lv_dir_t d = indev ? lv_indev_get_gesture_dir(indev) : LV_DIR_NONE;
    if (indev) lv_indev_wait_release(indev);
    return d;
}

static void page_event_cb(lv_event_t* e) {
    const lv_event_code_t code = lv_event_get_code(e);
    lv_obj_t* target = (lv_obj_t*)lv_event_get_target(e);
    const int act = target ? (int)(intptr_t)lv_obj_get_user_data(target) : 0;

    if (shown == SCREEN_TRIP_WAKE && trip_wake_ringing()) {          // any touch stops it
        if (code == LV_EVENT_GESTURE) gesture_dir();
        if (code == LV_EVENT_SHORT_CLICKED || code == LV_EVENT_GESTURE || code == LV_EVENT_LONG_PRESSED)
            trip_alarm_dismiss();
        return;
    }
    if (shown == SCREEN_TRIP_ALARMSET) {
        if (code == LV_EVENT_GESTURE) { gesture_dir(); ui_show_screen(SCREEN_TRIP_WAKE); }
        else if (code == LV_EVENT_LONG_PRESSED_REPEAT) alset_repeat(act);
        else if (code == LV_EVENT_SHORT_CLICKED) alset_click(act);
        return;
    }
    if (shown == SCREEN_TRIP_FACE) {
        if (code == LV_EVENT_GESTURE) {
            lv_indev_t* indev = lv_indev_active();
            const lv_dir_t dir = indev ? lv_indev_get_gesture_dir(indev) : LV_DIR_NONE;
            if (dir == LV_DIR_LEFT || dir == LV_DIR_RIGHT) {
                if (indev) lv_indev_wait_release(indev);
                trip_face_touch(false, 0, 0);
                home_go_page(dir == LV_DIR_LEFT ? +1 : -1);
            }
        } else if (code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING) {
            lv_indev_t* indev = lv_indev_active();
            lv_point_t p = {0, 0};
            if (indev) lv_indev_get_point(indev, &p);
            trip_face_touch(true, p.x, p.y);
        } else if (code == LV_EVENT_RELEASED || code == LV_EVENT_PRESS_LOST) {
            trip_face_touch(false, 0, 0);
        } else if (code == LV_EVENT_LONG_PRESSED) {
            const bool on = !trip_face_saver_mode();
            trip_face_set_saver_mode(on);
            trip_face_say(on ? "Screensaver: this face" : "Screensaver: wandering Clawds", 3000);
        } else if (code == LV_EVENT_SHORT_CLICKED) {
            trip_face_tap();
        }
        return;
    }
    if (shown == SCREEN_TRIP_GAME) {
        lv_indev_t* indev = lv_indev_active();
        lv_point_t p = {0, 0};
        if (indev) lv_indev_get_point(indev, &p);
        if (trip_game_running()) {
            if (code == LV_EVENT_PRESSED || code == LV_EVENT_PRESSING) trip_game_touch(code, act, p.x, p.y);
        } else if (code == LV_EVENT_GESTURE) {
            const lv_dir_t dir = indev ? lv_indev_get_gesture_dir(indev) : LV_DIR_NONE;
            if (dir == LV_DIR_LEFT || dir == LV_DIR_RIGHT) {
                if (indev) lv_indev_wait_release(indev);
                home_go_page(dir == LV_DIR_LEFT ? +1 : -1);
            }
        } else if (code == LV_EVENT_PRESSED && act == TRIP_GAME_ACT_MUTE) {
            trip_game_touch(code, act, p.x, p.y);
        } else if (code == LV_EVENT_SHORT_CLICKED && act != TRIP_GAME_ACT_MUTE) {
            trip_game_touch(LV_EVENT_PRESSED, act, p.x, p.y);
        }
        return;
    }
    if (code == LV_EVENT_GESTURE) {
        const lv_dir_t dir = gesture_dir();
        if (shown == SCREEN_HOME_SETUP) { ui_show_screen(SCREEN_TRIP_HOME); return; }   // the portal keeps running
        if (dir == LV_DIR_LEFT) home_go_page(+1);
        else if (dir == LV_DIR_RIGHT) home_go_page(-1);
        else if (shown == SCREEN_HOME_TIDES) {
            tide_day = (tide_day + (dir == LV_DIR_TOP ? 1 : -1) + 8) % 8;
            refresh_tides();
        }
        return;
    }
    if (code == LV_EVENT_LONG_PRESSED) { trip_brightness_cycle(); return; }
    if (code != LV_EVENT_SHORT_CLICKED) return;
    switch (shown) {
    case SCREEN_TRIP_HOME:
        if (act == ACT_ALARM)      ui_show_screen(SCREEN_TRIP_ALARMSET);
        else if (act == ACT_WIFI)  { if (!home_portal_active()) home_portal_start(); ui_show_screen(SCREEN_HOME_SETUP); }
        else if (act == ACT_TIDE)  ui_show_screen(SCREEN_HOME_TIDES);
        else                       ui_toggle_splash();
        break;
    case SCREEN_HOME_TIDES:
        tide_day = (tide_day + 1) % 8;
        refresh_tides();
        break;
    case SCREEN_HOME_SID:
        home_sid_tap();
        break;
    case SCREEN_TRIP_WAKE:
        ui_show_screen(SCREEN_TRIP_ALARMSET);
        break;
    default:
        break;
    }
}

// ---------------------------------------------------------------------------
// Public
// ---------------------------------------------------------------------------

static void lazy_build(lv_obj_t** pg, void (*build)(lv_obj_t*)) {
    if (*pg) return;
    const size_t f0 = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    build(ui_scr);
    lv_obj_move_to_index(*pg, lv_obj_get_index(pg_saver));
    Serial.printf("ui: page built, %d B of heap (free %u)\n", (int)(f0 - heap_caps_get_free_size(MALLOC_CAP_INTERNAL)),
                  (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
}

static void lazy_drop(lv_obj_t** pg) {
    if (!*pg) return;
    lv_obj_add_flag(*pg, LV_OBJ_FLAG_HIDDEN);
    lv_obj_delete_async(*pg);
    *pg = nullptr;
}

static void build_sid(lv_obj_t* scr) {
    pg_sid = page(scr);
    home_sid_build(pg_sid);
}

static void pull_data(void) {
    home_net_get(&d_city, &d_spot, &d_marine, &d_water);
    home_net_tides(&d_tides);
}

void trip_ui_init(lv_obj_t* scr) {
    trip_mem_mark("ui_pre_home");
    ui_scr = scr;
    W = board_caps().width;
    H = board_caps().height;
    f_small = font_styrene_24; f_small.fallback = &font_trip_sym_24;
    f_body  = font_styrene_28; f_body.fallback  = &font_trip_sym_28;
    f_title = font_tiempos_34; f_title.fallback = &font_trip_sym_34;
    f_big   = font_styrene_48; f_big.fallback   = &font_trip_sym_34;
    build_home(scr); trip_mem_mark("home");
    pg_game = page(scr);
    trip_game_build(pg_game, &f_small, &f_body, &f_title); trip_mem_mark("game");
    pg_face = page(scr);
    trip_face_build(pg_face, &f_body); trip_mem_mark("face");
    pg_wake = page(scr);
    trip_wake_build(pg_wake, &f_small, &f_body, &f_title); trip_mem_mark("wake");
    build_saver(scr); trip_mem_mark("saver");
}

bool trip_is_trip_screen(screen_t s) { return s >= SCREEN_TRIP_HOME && s <= SCREEN_TRIP_ALARM; }

void trip_ui_hide_all(void) {
    if (!pg_home) return;
    lv_obj_add_flag(pg_home, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(pg_game, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(pg_face, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(pg_wake, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(pg_saver, LV_OBJ_FLAG_HIDDEN);
    lazy_drop(&pg_tides);
    lazy_drop(&pg_fish);
    lazy_drop(&pg_setup);
    lazy_drop(&pg_alset);
    if (shown == SCREEN_HOME_SID) home_sid_hide();
    lazy_drop(&pg_sid);
    ed_view = nullptr;
    ed_open = false;
    if (shown == SCREEN_TRIP_WAKE) trip_wake_hide();
    if (shown == SCREEN_TRIP_FACE || sv_face) trip_face_hide();
    sv_face = false;
    if (shown == SCREEN_TRIP_GAME) trip_game_hide();
    if (shown == SCREEN_TRIP_SAVER) trip_saver_shown(false);
    shown = SCREEN_SPLASH;
}

void trip_ui_show(screen_t s) {
    if (!pg_home) return;
    const screen_t prev = shown;
    shown = s;
    // Offline: a page change retries Wi-Fi now (a phone hotspot may only be up
    // for a minute). At most every 10 s.
    static uint32_t last_kick_ms = 0;
    if (!home_net_connected() && home_has_networks() && millis() - last_kick_ms >= 10000) {
        last_kick_ms = millis();
        home_net_kick();
    }
    (void)prev;
    switch (s) {
    case SCREEN_TRIP_HOME:
        refresh_home();
        lv_obj_clear_flag(pg_home, LV_OBJ_FLAG_HIDDEN);
        break;
    case SCREEN_HOME_TIDES:
        lazy_build(&pg_tides, build_tides);
        tide_day = 0;
        refresh_tides();
        lv_obj_clear_flag(pg_tides, LV_OBJ_FLAG_HIDDEN);
        break;
    case SCREEN_HOME_FISH:
        lazy_build(&pg_fish, build_fish);
        refresh_fish();
        lv_obj_clear_flag(pg_fish, LV_OBJ_FLAG_HIDDEN);
        break;
    case SCREEN_HOME_SID:
        lazy_build(&pg_sid, build_sid);
        lv_obj_clear_flag(pg_sid, LV_OBJ_FLAG_HIDDEN);
        home_sid_show();
        break;
    case SCREEN_HOME_SETUP:
        lazy_build(&pg_setup, build_setup);
        refresh_setup();
        lv_obj_clear_flag(pg_setup, LV_OBJ_FLAG_HIDDEN);
        break;
    case SCREEN_TRIP_ALARMSET:
        lazy_build(&pg_alset, build_alset);
        open_editor();
        lv_obj_clear_flag(pg_alset, LV_OBJ_FLAG_HIDDEN);
        break;
    case SCREEN_TRIP_GAME:
        lv_obj_clear_flag(pg_game, LV_OBJ_FLAG_HIDDEN);
        trip_game_show();
        break;
    case SCREEN_TRIP_SAVER:
        trip_saver_shown(true);
        if (trip_face_saver_mode()) {
            sv_face = true;
            trip_face_show(true);
            lv_obj_clear_flag(pg_face, LV_OBJ_FLAG_HIDDEN);
            break;
        }
        refresh_saver();
        lv_obj_clear_flag(pg_saver, LV_OBJ_FLAG_HIDDEN);
        break;
    case SCREEN_TRIP_FACE:
        trip_face_show(false);
        lv_obj_clear_flag(pg_face, LV_OBJ_FLAG_HIDDEN);
        break;
    case SCREEN_TRIP_WAKE:
        lv_obj_clear_flag(pg_wake, LV_OBJ_FLAG_HIDDEN);
        trip_wake_show();
        break;
    default:
        // Any other trip screen has no page here: go Home.
        shown = SCREEN_TRIP_HOME;
        refresh_home();
        lv_obj_clear_flag(pg_home, LV_OBJ_FLAG_HIDDEN);
        break;
    }
}

void home_ui_refresh(void) {
    pull_data();
    refresh_home();
    if (shown == SCREEN_HOME_TIDES) refresh_tides();
    if (shown == SCREEN_HOME_FISH) refresh_fish();
    if (shown == SCREEN_HOME_SETUP) refresh_setup();
}

void home_ui_tick(void) {
    if (!pg_home) return;
    if (shown == SCREEN_TRIP_GAME) trip_game_tick();
    if (shown == SCREEN_TRIP_FACE || sv_face) trip_face_tick();
    if (shown == SCREEN_TRIP_WAKE) trip_wake_tick();
    if (shown == SCREEN_HOME_SID) home_sid_tick();
    note_tick();
    trip_saver_tick();

    static uint32_t last_ms = 0;
    if (millis() - last_ms < 1000) return;
    last_ms = millis();
    static int last_min = -1;
    static uint32_t st_ms = 0;
    const int min_now = trip_clock_ok() ? (int)(trip_now() / 60) : -1;
    const bool new_minute = min_now != last_min;
    last_min = min_now;
    switch (shown) {
    case SCREEN_TRIP_HOME:
        if (new_minute || millis() - st_ms > 10000) { st_ms = millis(); refresh_home(); }
        break;
    case SCREEN_HOME_TIDES:
        if (new_minute && min_now % 5 == 0) refresh_tides();
        break;
    case SCREEN_HOME_FISH:
        if (new_minute) refresh_fish();
        break;
    case SCREEN_HOME_SETUP:
        if (millis() - st_ms > 2000) { st_ms = millis(); refresh_setup(); }
        // Saved and online: back to Home after a moment.
        if (!home_portal_active() && s_joining[0] && home_net_connected() && millis() - s_joining_ms > 8000)
            ui_show_screen(SCREEN_TRIP_HOME);
        break;
    case SCREEN_TRIP_SAVER:
        if (new_minute) refresh_saver();
        break;
    default:
        break;
    }
}

#endif

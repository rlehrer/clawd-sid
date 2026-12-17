#include "trip_pix.h"
#if TRIP_BUDDY

#include <Arduino.h>
#include <esp_random.h>
#include "splash.h"
#include "charge_anim.h"
#include "ui.h"
#include "hal/display_hal.h"

PixRect pix_union(const PixRect& a, const PixRect& b) {
    if (pix_empty(a)) return b;
    if (pix_empty(b)) return a;
    const int x1 = a.x < b.x ? a.x : b.x, y1 = a.y < b.y ? a.y : b.y;
    const int x2 = (a.x + a.w > b.x + b.w) ? a.x + a.w : b.x + b.w;
    const int y2 = (a.y + a.h > b.y + b.h) ? a.y + a.h : b.y + b.h;
    return PixRect{(int16_t)x1, (int16_t)y1, (int16_t)(x2 - x1), (int16_t)(y2 - y1)};
}

bool pix_overlap(const PixRect& a, const PixRect& b) {
    return !pix_empty(a) && !pix_empty(b) && a.x < b.x + b.w && b.x < a.x + a.w && a.y < b.y + b.h && b.y < a.y + a.h;
}

bool pix_can_draw(void) {
    size_t bytes = 0;
    return splash_scratch(&bytes) && !charge_anim_is_active() && !ui_pair_overlay_active();
}

bool pix_present(PixRect r, const PixRect& clip, PixPaint paint, void* ctx) {
    if (pix_empty(r)) return true;
    size_t bytes = 0;
    uint16_t* buf = splash_scratch(&bytes);
    if (!buf || charge_anim_is_active() || ui_pair_overlay_active()) return false;
    // Clip, then grow to even edges (CO5300 needs even x/y/w/h).
    int x1 = r.x, y1 = r.y, x2 = r.x + r.w, y2 = r.y + r.h;
    if (x1 < clip.x) x1 = clip.x;
    if (y1 < clip.y) y1 = clip.y;
    if (x2 > clip.x + clip.w) x2 = clip.x + clip.w;
    if (y2 > clip.y + clip.h) y2 = clip.y + clip.h;
    if (x1 >= x2 || y1 >= y2) return true;
    x1 &= ~1; y1 &= ~1;
    x2 = (x2 + 1) & ~1; y2 = (y2 + 1) & ~1;
    const int w = x2 - x1;
    int rows = (int)(bytes / 2) / w;
    rows &= ~1;
    if (rows < 2) return false;
    for (int y = y1; y < y2; y += rows) {
        const int h = (y2 - y < rows) ? y2 - y : rows;
        memset(buf, 0, (size_t)w * h * 2);
        PixBand b = {buf, (int16_t)x1, (int16_t)y, (int16_t)w, (int16_t)h};
        paint(b, ctx);
        display_hal_draw_bitmap(x1, y, w, h, buf);
    }
    return true;
}

void pix_fill(const PixBand& b, int x, int y, int w, int h, uint16_t c) {
    int x1 = x < b.x ? b.x : x, y1 = y < b.y ? b.y : y;
    int x2 = x + w > b.x + b.w ? b.x + b.w : x + w;
    int y2 = y + h > b.y + b.h ? b.y + b.h : y + h;
    for (int yy = y1; yy < y2; yy++) {
        uint16_t* p = b.buf + (yy - b.y) * b.w + (x1 - b.x);
        for (int xx = x1; xx < x2; xx++) *p++ = c;
    }
}

void pix_blit(const PixBand& b, const PixArt& a, const uint16_t* pal, int x, int y, int s, bool flip) {
    const int W = a.w * s, H = a.h * s;
    if (x >= b.x + b.w || y >= b.y + b.h || x + W <= b.x || y + H <= b.y) return;
    const int y1 = y < b.y ? b.y : y, y2 = (y + H > b.y + b.h) ? b.y + b.h : y + H;
    const int x1 = x < b.x ? b.x : x, x2 = (x + W > b.x + b.w) ? b.x + b.w : x + W;
    for (int yy = y1; yy < y2; yy++) {
        const char* row = a.px + ((yy - y) / s) * a.w;
        uint16_t* p = b.buf + (yy - b.y) * b.w + (x1 - b.x);
        for (int xx = x1; xx < x2; xx++, p++) {
            int cx = (xx - x) / s;
            if (flip) cx = a.w - 1 - cx;
            const char ch = row[cx];
            if (ch >= '0' && ch <= '9') *p = pal[ch - '0'];
        }
    }
}

// ---- LVGL flush tracking ----
static volatile bool    fl_any = false;
static volatile int16_t fl_x1, fl_y1, fl_x2, fl_y2;

void pix_note_flush(int x1, int y1, int x2, int y2) {
    if (!fl_any) { fl_x1 = x1; fl_y1 = y1; fl_x2 = x2; fl_y2 = y2; fl_any = true; return; }
    if (x1 < fl_x1) fl_x1 = x1;
    if (y1 < fl_y1) fl_y1 = y1;
    if (x2 > fl_x2) fl_x2 = x2;
    if (y2 > fl_y2) fl_y2 = y2;
}

bool pix_take_flushed(PixRect* r) {
    if (!fl_any) return false;
    fl_any = false;
    *r = PixRect{fl_x1, fl_y1, (int16_t)(fl_x2 - fl_x1 + 1), (int16_t)(fl_y2 - fl_y1 + 1)};
    return true;
}

static uint32_t rng = 0;
uint32_t pix_rand(void) {
    if (!rng) rng = esp_random() | 1;
    rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
    return rng;
}

#endif  // TRIP_BUDDY

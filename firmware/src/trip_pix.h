#pragma once
// Trip Buddy direct-draw helpers for the game and the screensaver.
//
// The C6 has no PSRAM, so there is no full-screen canvas. Instead a caller
// repaints small rectangles: pix_present() walks the rectangle in bands that
// fit the splash's strip buffer (splash_scratch, 7.5 KB, free while the splash
// and the alarm creature are off), clears each band to black, lets the caller
// paint whatever overlaps it, and pushes it to the panel. The LVGL page under
// such an area must be plain black there.
//
// LVGL repaints over us whenever it redraws something in that area (page
// switch, an overlay closing). The flush callback reports every flushed area
// (pix_note_flush) so the owner can repaint exactly that part.

#include "trip.h"
#if TRIP_BUDDY
#include <stdint.h>
#include <stddef.h>

// Pixel art: w*h characters, row by row. '.' = transparent, '0'..'9' index a
// 10-entry RGB565 palette.
struct PixArt {
    uint8_t     w, h;
    const char* px;
};

struct PixRect {
    int16_t x, y, w, h;
};

static inline bool pix_empty(const PixRect& r) { return r.w <= 0 || r.h <= 0; }
PixRect pix_union(const PixRect& a, const PixRect& b);
bool    pix_overlap(const PixRect& a, const PixRect& b);

// One band being painted: screen rect + its pixels (w*h, row-major).
struct PixBand {
    uint16_t* buf;
    int16_t   x, y, w, h;
};

typedef void (*PixPaint)(const PixBand& b, void* ctx);

// Repaint `r` (clipped to `clip`, grown to even edges for the panel). False if
// the strip buffer is busy or an overlay (pairing, charging) is on top.
bool pix_present(PixRect r, const PixRect& clip, PixPaint paint, void* ctx);
bool pix_can_draw(void);

// Paint helpers (clip to the band).
void pix_fill(const PixBand& b, int x, int y, int w, int h, uint16_t c);
void pix_blit(const PixBand& b, const PixArt& a, const uint16_t* pal, int x, int y, int scale, bool flip = false);
static inline uint16_t pix_half(uint16_t c) { return (c >> 1) & 0x7BEF; }   // RGB565 at 50 %

// Areas LVGL flushed since the last pix_take_flushed (their union).
void pix_note_flush(int x1, int y1, int x2, int y2);
bool pix_take_flushed(PixRect* r);

// Small xorshift PRNG (no libc rand state shared with anyone).
uint32_t pix_rand(void);
static inline int pix_rand_range(int lo, int hi) { return lo + (int)(pix_rand() % (uint32_t)(hi - lo + 1)); }
#endif

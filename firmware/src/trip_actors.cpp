// Mini Clawd actors - see trip_actors.h. The walk / peek / wave / nap /
// bullet-train moves came from trip_saver.cpp unchanged; sweeping, juggling,
// fishing, reading and tripping were added for the Clawd alarm page.

#include "trip_actors.h"
#if TRIP_BUDDY

#include "trip_sprites.h"

#define S  TRIP_ACT_S
#define CW TRIP_ACT_CW
#define CH TRIP_ACT_CH
#define LH TRIP_ACT_LANE_H
#define SCR 480

// TA_TRIP: frames lying on his back, then dazed, then he walks on.
#define TRIP_FLOP_T 26
#define TRIP_DAZE_T 10
// TA_FISH: the pond in front of him, and when the fish jumps.
#define POND_W 54
#define FISH_JUMP_T 26

static inline PixRect R(int x, int y, int w, int h) { return PixRect{(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h}; }

static void scale_pal(uint16_t* out, const uint16_t* in, int pct) {
    for (int i = 0; i < 10; i++) {
        const uint16_t c = in[i];
        out[i] = pct >= 100 ? c : pct >= 75 ? (uint16_t)(pix_half(c) + pix_half(pix_half(c))) : pix_half(c);
    }
}

void trip_act_pal(TripActPal* p, int pct) {
    scale_pal(p->clawd, CLAWD_PAL, pct);
    scale_pal(p->hat, HAT_PAL, pct);
    scale_pal(p->z, ZZZ_PAL, pct);
    scale_pal(p->train, TRAIN_PAL, pct);
    scale_pal(p->prop, PROP_PAL, pct);
}

static int clawd_y(const TripActor& a) { return a.lane + LH - CH; }

static bool fallen(const TripActor& a) { return a.kind == TA_TRIP && a.t >= a.t2 && a.t < a.t2 + TRIP_FLOP_T; }

static int pond_x(const TripActor& a) { return a.dir > 0 ? a.x + CW + 4 : a.x - 4 - POND_W; }

// ---- Setup ----

void trip_act_begin(TripActor& a, uint8_t kind, int16_t lane, int8_t dir) {
    a.kind = kind;
    a.hat = TH_NONE;
    a.dir = dir < 0 ? -1 : 1;
    a.lane = lane;
    a.t = 0;
    a.t2 = 0;
    a.px = 0;
    a.drawn = R(0, 0, 0, 0);
    switch (kind) {
    case TA_TRAIN:
        a.x = a.dir > 0 ? -28 * S : SCR;
        a.len = (SCR + 28 * S) / 9 + 2;
        break;
    case TA_WALK:
        a.x = a.dir > 0 ? -CW : SCR;
        a.len = (SCR + CW) / 3 + 2;
        break;
    case TA_PEEK:
        a.x = a.dir > 0 ? -CW : SCR;           // dir > 0: from the left edge
        a.len = 90;
        break;
    case TA_WAVE:
        a.x = (int16_t)pix_rand_range(24, SCR - 24 - CW);
        a.len = 54;
        break;
    case TA_SLEEP:
        a.x = (pix_rand() & 1) ? 16 : SCR - 16 - (CW + 24);
        a.len = 150;
        break;
    case TA_SWEEP:                              // broom first, from off screen
        a.x = a.dir > 0 ? -CW - 36 : SCR + 36;
        a.len = (SCR + CW + 72) / 2 + 2;
        break;
    case TA_JUGGLE:
        a.x = (int16_t)pix_rand_range(40, SCR - 40 - CW);
        a.len = 150;
        break;
    case TA_FISH:
        a.x = a.dir > 0 ? (int16_t)pix_rand_range(24, SCR - 24 - CW - 4 - POND_W)
                        : (int16_t)pix_rand_range(24 + 4 + POND_W, SCR - 24 - CW);
        a.len = 170;
        break;
    case TA_READ:
        a.x = (int16_t)pix_rand_range(24, SCR - 24 - CW);
        a.len = 160;
        break;
    case TA_TRIP: {
        a.x = a.dir > 0 ? -CW : SCR;
        a.px = (int16_t)pix_rand_range(140, 300);
        // Walk 3 px a frame until his front foot is on the peel.
        const int to = a.dir > 0 ? (a.px + 10) - (a.x + CW - 8) : (a.x + 8) - (a.px + 10);
        a.t2 = (uint16_t)(to / 3);
        const int hit_x = a.x + a.dir * 3 * a.t2;
        const int rest = a.dir > 0 ? SCR - hit_x : hit_x + CW;
        a.len = a.t2 + TRIP_FLOP_T + TRIP_DAZE_T + rest / 3 + 2;
        break;
    }
    default:
        a.kind = TA_NONE;
        a.len = 0;
        break;
    }
}

// ---- Motion ----

bool trip_act_step(TripActor& a) {
    if (a.kind == TA_NONE) return false;
    a.t++;
    switch (a.kind) {
    case TA_WALK:  a.x += 3 * a.dir; break;
    case TA_TRAIN: a.x += 9 * a.dir; break;
    case TA_SWEEP: a.x += 2 * a.dir; break;
    case TA_PEEK: {
        // Slide in two thirds of the way, look around, slide back out.
        const int in = CW * 2 / 3;
        const int out_at = a.len - 15;
        int shown_px;
        if (a.t < 15)          shown_px = in * a.t / 15;
        else if (a.t < out_at) shown_px = in;
        else                   shown_px = in * (a.len - a.t) / 15;
        a.x = a.dir > 0 ? -CW + shown_px : SCR - shown_px;
        break;
    }
    case TA_TRIP:
        if (a.t <= a.t2) a.x += 3 * a.dir;
        else if (a.t <= a.t2 + 10) a.px += 3 * a.dir;            // the peel skids on
        else if (a.t > a.t2 + TRIP_FLOP_T + TRIP_DAZE_T) a.x += 3 * a.dir;
        break;
    default: break;
    }
    return a.t < a.len;
}

PixRect trip_act_rect(const TripActor& a) {
    const int cy = clawd_y(a);
    switch (a.kind) {
    case TA_WALK: case TA_PEEK: case TA_WAVE: {
        const int top = a.hat != TH_NONE ? cy - 15 : cy;
        return R(a.x, top, CW, cy + CH - top);
    }
    case TA_SLEEP:  return R(a.x, a.lane, CW + 24, LH);        // the z's stay inside
    case TA_TRAIN:  return R(a.x, a.lane + 16, 28 * S, LH - 16);
    case TA_SWEEP:  return R(a.x - 36, a.lane, CW + 72, LH);   // broom + dust on either side
    case TA_JUGGLE: return R(a.x - 4, a.lane, CW + 8, LH);
    case TA_FISH:   return a.dir > 0 ? R(a.x, a.lane, CW + 4 + POND_W, LH) : R(a.x - 4 - POND_W, a.lane, CW + 4 + POND_W, LH);
    case TA_READ:   return R(a.x, cy, CW, CH);
    case TA_TRIP:   return pix_union(R(a.x, a.lane + 8, CW, LH - 8), R(a.px, a.lane + LH - 12, 7 * S, 12));
    default:        return R(0, 0, 0, 0);
    }
}

// ---- Paint ----

// A straight line of w x w squares (rod, broom handle, fishing line).
static void seg(const PixBand& b, int x0, int y0, int x1, int y1, int w, uint16_t c) {
    const int dx = x1 - x0, dy = y1 - y0;
    const int n = (abs(dx) > abs(dy) ? abs(dx) : abs(dy));
    for (int i = 0; i <= n; i++) {
        const int x = n ? x0 + dx * i / n : x0, y = n ? y0 + dy * i / n : y0;
        pix_fill(b, x, y, w, w, c);
    }
}

static void paint_walker(const PixBand& b, const TripActor& a, const TripActPal& p, int every) {
    const bool step = (a.t / every) & 1;
    pix_blit(b, step ? CLAWD_B : CLAWD_A, p.clawd, a.x, clawd_y(a), S, a.dir < 0);
}

void trip_act_paint(const PixBand& b, const TripActor& a, const TripActPal& p) {
    const int cy = clawd_y(a);
    switch (a.kind) {
    case TA_WALK:
    case TA_WAVE:
        paint_walker(b, a, p, a.kind == TA_WALK ? 4 : 6);
        break;
    case TA_PEEK: {
        const int ph = a.t % 40;
        pix_blit(b, (a.t > 14 && ph >= 36) ? CLAWD_BLINK : CLAWD_A, p.clawd, a.x, cy, S);
        break;
    }
    case TA_SLEEP: {
        pix_blit(b, CLAWD_SLEEP, p.clawd, a.x, a.lane + LH - 8 * S, S);
        // Two z's float up and fade out, one after the other.
        for (int k = 0; k < 2; k++) {
            const int ph = (int)((a.t + k * 30) % 60);
            if (ph >= 45) continue;
            const int zs = ph < 20 ? 2 : 3;
            pix_blit(b, ZZZ, p.z, a.x + CW - 6 + ph / 4 + k * 6, a.lane + LH - 8 * S - 12 - ph / 2, zs);
        }
        break;
    }
    case TA_TRAIN: {
        const int ty = a.lane + LH - 8 * S;
        // The rider (scale 2) sits on the roof, a bit behind the nose.
        const int rx = a.dir > 0 ? a.x + 28 * S - 30 - 24 : a.x + 24;
        pix_blit(b, ((a.t / 6) & 1) ? CLAWD_B : CLAWD_A, p.clawd, rx, ty - 26 + 2, 2);
        pix_blit(b, TRAIN, p.train, a.x, ty, S, a.dir < 0);
        break;
    }
    case TA_SWEEP: {
        // Arms down, a little bob; the broom swings in front and pushes dust ahead.
        const int bob = (a.t / 3) & 1;
        pix_blit(b, CLAWD_A, p.clawd, a.x, cy + bob, S, a.dir < 0);
        const int swing = ((a.t / 3) % 4 < 2) ? 4 : -2;
        const int hx = a.dir > 0 ? a.x + CW - 3 : a.x + 1;     // the front hand
        const int fx = hx + a.dir * (14 + swing);               // bristles on the floor
        const int fy = a.lane + LH - 9;
        seg(b, hx, cy + 17, fx, fy, 2, p.prop[6]);
        pix_fill(b, fx - 7, fy, 14, 9, p.prop[7]);
        pix_fill(b, fx - 7, fy, 14, 2, p.prop[6]);
        for (int k = 0; k < 3; k++) {                            // dust, drifting up and away
            const int ph = (int)((a.t + k * 5) % 15);
            pix_fill(b, fx + a.dir * (8 + ph), fy + 4 - ph / 2 - k * 3, 3, 3, pix_half(p.prop[8]));
        }
        break;
    }
    case TA_JUGGLE: {
        // Three balls in a cascade over his head; the arm that throws goes up.
        const int P = 16;                                         // frames per throw
        const int hy = cy + 6 * S, xl = a.x + 2, xr = a.x + CW - 8;
        pix_blit(b, ((a.t / (P / 2)) & 1) ? CLAWD_B : CLAWD_A, p.clawd, a.x, cy, S);
        static const uint8_t col[3] = {3, 4, 5};
        for (int i = 0; i < 3; i++) {
            const int ph = (int)((a.t + i * (2 * P) / 3) % (2 * P));
            const int u = ph % P;                                 // 0..P-1 along this throw
            const bool l2r = ph < P;
            const int bx = l2r ? xl + (xr - xl) * u / P : xr - (xr - xl) * u / P;
            const int by = hy - 40 * 4 * u * (P - u) / (P * P);
            pix_fill(b, bx, by, 6, 6, p.prop[col[i]]);
        }
        break;
    }
    case TA_FISH: {
        // Standing at a little pond with a rod; near the end a fish jumps and
        // he throws his arms up.
        const int px = pond_x(a), wy = a.lane + LH - 8;
        pix_fill(b, px, wy, POND_W, 8, p.prop[9]);
        const int jump0 = a.len - 40;
        const bool cheer = a.t >= jump0 + 10;
        pix_blit(b, cheer && ((a.t / 5) & 1) ? CLAWD_B : CLAWD_A, p.clawd, a.x, cy, S, a.dir < 0);
        const int hx = a.dir > 0 ? a.x + CW - 3 : a.x + 1, hy = cy + 17;
        const int tx = hx + a.dir * 30, ty = cy - 8;              // rod tip, over the water
        seg(b, hx, hy, tx, ty, 2, p.prop[6]);
        const int bob = (a.t / 8) & 1;
        if (!cheer) {
            seg(b, tx, ty, tx, wy - 2 + bob, 1, pix_half(p.prop[8]));
            pix_fill(b, tx - 2, wy - 3 + bob, 4, 4, p.prop[3]);   // bobber
        }
        if (a.t >= jump0 && a.t < jump0 + FISH_JUMP_T) {         // the fish leaps out and back
            const int u = a.t - jump0;
            const int fx = px + POND_W / 2 - 6 + a.dir * (u - FISH_JUMP_T / 2);
            const int fy = wy - 4 - 34 * 4 * u * (FISH_JUMP_T - u) / (FISH_JUMP_T * FISH_JUMP_T);
            pix_blit(b, FISH, p.prop, fx, fy, 2, a.dir < 0);
        }
        break;
    }
    case TA_READ: {
        // A book in front of him; the eyes peek over it, a page turns now and then.
        const int ph = a.t % 70;
        pix_blit(b, ph >= 66 ? CLAWD_BLINK : CLAWD_A, p.clawd, a.x, cy, S);
        const bool flip = (a.t % 45) >= 39;
        pix_blit(b, flip ? BOOK_FLIP : BOOK, p.prop, a.x + (CW - 9 * S) / 2, cy + 4 * S, S);
        break;
    }
    case TA_TRIP: {
        pix_blit(b, PEEL, p.prop, a.px, a.lane + LH - 12, S, a.dir < 0);
        if (fallen(a)) {
            pix_blit(b, CLAWD_FLOP, p.clawd, a.x, a.lane + LH - 8 * S, S);
            // A star circles over him.
            static const int8_t ox[8] = {0, 9, 13, 9, 0, -9, -13, -9}, oy[8] = {-4, -3, 0, 3, 4, 3, 0, -3};
            const int k = (a.t / 2) & 7;
            pix_blit(b, STAR, p.prop, a.x + CW / 2 - 5 + ox[k], a.lane + 14 + oy[k], 2);
        } else if (a.t >= a.t2 && a.t < a.t2 + TRIP_FLOP_T + TRIP_DAZE_T) {
            pix_blit(b, CLAWD_BLINK, p.clawd, a.x, cy, S, a.dir < 0);   // up again, dazed
        } else {
            paint_walker(b, a, p, 4);
        }
        break;
    }
    default: break;
    }
    if (a.hat != TH_NONE && (a.kind == TA_WALK || a.kind == TA_PEEK || a.kind == TA_WAVE)) {
        const PixArt& h = a.hat == TH_PARTY ? PARTY_HAT : CHEF_HAT;
        const int hs = 2;
        const int hx = a.x + (CW - h.w * hs) / 2;
        // Arms-up frames lift the body one cell; the hat rides with it.
        pix_blit(b, h, p.hat, hx, cy - h.h * hs + 3, hs);
    }
}

#endif  // TRIP_BUDDY

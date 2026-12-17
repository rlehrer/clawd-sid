// Trip Buddy Face: motion and poke detection. Pure C++ (no Arduino), so
// test/test_trip_logic runs the same code and the same simulated motions the
// `face sim ...` serial commands feed the board.
//
// Input: accelerometer samples in g in the *screen* frame (hal/imu_hal.h):
// +x right, +y down (as the picture is drawn), +z out of the screen toward the
// viewer. A board at rest reads 1 g pointing UP, so standing with the buttons
// on top reads y ~ -1, lying face up z ~ +1, lying face down z ~ -1.
//
// Thresholds (one sample every TM_SAMPLE_MS while the Face is visible):
//   gravity     low-pass of the reading, TM_GRAV_ALPHA per sample (~250 ms).
//   dyn         |reading - gravity| in g: what the hand adds.
//   shake       energy e = e*TM_DECAY + max(0, dyn - TM_NOISE_G) per sample.
//               small: e >= TM_SMALL_E and >= TM_ACTIVE_MIN of the last 20
//               samples (0.8 s) had dyn > TM_ACTIVE_G (a single knock or
//               setting him down does not count). big: e >= TM_BIG_E, or e
//               stays >= TM_SMALL_E for TM_LONG_MS. One event of each kind per
//               episode; the next needs e < TM_REARM_E first.
//   tilt        sideways = gravity x: starts past sin 15 deg, ends under
//               sin 10 deg, full slide at sin 37 deg. Front/back (y) only
//               counts while lying flat (|z| > 0.8), else standing upright
//               would always "tilt" down. No tilt event during a shake.
//   face down   gravity z < -0.8 (within ~37 deg of flat), dyn < 0.15 g, for
//               2 s -> asleep. Awake when z > -0.5 again (~60 deg up).
//   pokes       a tap = press + release inside LVGL's short-click time that
//               moved < TP_MOVE_PX; within TP_EYE_PAD of an eye = a poke.
//               TP_RAPID_N taps within TP_RAPID_MS = grumpy.
#pragma once
#include <stdint.h>
#include <string.h>
#include <math.h>

#define TM_SAMPLE_MS   40        // 25 Hz
#define TM_GRAV_ALPHA  0.15f
#define TM_NOISE_G     0.25f
#define TM_ACTIVE_G    0.50f
#define TM_ACTIVE_MIN  4
#define TM_DECAY       0.85f
#define TM_SMALL_E     1.2f
#define TM_BIG_E       4.5f
#define TM_LONG_MS     1500
#define TM_REARM_E     0.3f
#define TM_TILT_ON     0.26f     // sin 15 deg
#define TM_TILT_OFF    0.17f     // sin 10 deg
#define TM_TILT_FULL   0.60f     // sin 37 deg
#define TM_FLAT_Z      0.80f
#define TM_DOWN_Z     -0.80f
#define TM_STILL_G     0.15f
#define TM_DOWN_MS     2000
#define TM_UP_Z       -0.50f

#define TP_MOVE_PX     24
#define TP_EYE_PAD     20
#define TP_RAPID_N     3
#define TP_RAPID_MS    2000

enum TmEvent : uint8_t {
    TM_EV_NONE = 0,
    TM_EV_SHAKE_SMALL,
    TM_EV_SHAKE_BIG,
    TM_EV_FACE_DOWN,
    TM_EV_FACE_UP,
    TM_EV_TILT,           // a sideways (or, lying flat, any) tilt just began
};

struct TripMotion {
    float    gx, gy, gz;      // gravity estimate
    float    dyn, energy;
    float    tilt_x, tilt_y;  // -1..1 toward the LOW side (screen frame), 0 when level
    uint32_t hist;            // bit per sample: dyn > TM_ACTIVE_G
    uint16_t shake_ms, still_ms;
    uint8_t  shake;           // 0 none, 1 small fired, 2 big fired (this episode)
    bool     inited, down, tilted;
};

static inline void trip_motion_reset(TripMotion* m) { memset(m, 0, sizeof(*m)); }

static inline int tm_popcount20(uint32_t v) {
    v &= 0xFFFFFu;
    int n = 0;
    while (v) { v &= v - 1; n++; }
    return n;
}

// Low side along one axis: 0 inside TM_TILT_OFF, +-1 at TM_TILT_FULL.
static inline float tm_slide(float g) {
    const float a = fabsf(g);
    if (a <= TM_TILT_OFF) return 0.0f;
    float v = (a - TM_TILT_OFF) / (TM_TILT_FULL - TM_TILT_OFF);
    if (v > 1.0f) v = 1.0f;
    return g > 0 ? -v : v;    // the reading points up: the low side is opposite
}

// Feed one sample; returns at most one event (the most important).
static inline TmEvent trip_motion_step(TripMotion* m, float x, float y, float z) {
    if (!m->inited) {
        m->gx = x; m->gy = y; m->gz = z;
        m->inited = true;
        return TM_EV_NONE;
    }
    m->gx += (x - m->gx) * TM_GRAV_ALPHA;
    m->gy += (y - m->gy) * TM_GRAV_ALPHA;
    m->gz += (z - m->gz) * TM_GRAV_ALPHA;
    const float dx = x - m->gx, dy = y - m->gy, dz = z - m->gz;
    m->dyn = sqrtf(dx * dx + dy * dy + dz * dz);
    m->hist = (m->hist << 1) | (m->dyn > TM_ACTIVE_G ? 1u : 0u);
    m->energy = m->energy * TM_DECAY + (m->dyn > TM_NOISE_G ? m->dyn - TM_NOISE_G : 0.0f);

    TmEvent ev = TM_EV_NONE;

    // Face down / up.
    if (!m->down) {
        if (m->gz < TM_DOWN_Z && m->dyn < TM_STILL_G) {
            m->still_ms += TM_SAMPLE_MS;
            if (m->still_ms >= TM_DOWN_MS) { m->down = true; m->still_ms = 0; ev = TM_EV_FACE_DOWN; }
        } else {
            m->still_ms = 0;
        }
    } else if (m->gz > TM_UP_Z) {
        m->down = false;
        ev = TM_EV_FACE_UP;
    }

    // Shake.
    if (m->energy >= TM_SMALL_E) { if (m->shake_ms < 60000) m->shake_ms += TM_SAMPLE_MS; }
    else m->shake_ms = 0;
    if (m->shake < 2 && (m->energy >= TM_BIG_E || m->shake_ms >= TM_LONG_MS)) {
        m->shake = 2;
        if (ev == TM_EV_NONE) ev = TM_EV_SHAKE_BIG;
    } else if (m->shake == 0 && m->energy >= TM_SMALL_E && tm_popcount20(m->hist) >= TM_ACTIVE_MIN) {
        m->shake = 1;
        if (ev == TM_EV_NONE) ev = TM_EV_SHAKE_SMALL;
    } else if (m->shake && m->energy < TM_REARM_E) {
        m->shake = 0;
    }

    // Tilt (from the gravity estimate, normalised).
    const float g = sqrtf(m->gx * m->gx + m->gy * m->gy + m->gz * m->gz);
    if (g > 0.5f) {
        const float nx = m->gx / g, ny = m->gy / g, nz = m->gz / g;
        const bool flat = fabsf(nz) > TM_FLAT_Z;
        const float ax = fabsf(nx), ay = flat ? fabsf(ny) : 0.0f;
        const bool was = m->tilted;
        if (!m->tilted && (ax > TM_TILT_ON || ay > TM_TILT_ON)) m->tilted = true;
        else if (m->tilted && ax < TM_TILT_OFF && ay < TM_TILT_OFF) m->tilted = false;
        m->tilt_x = m->tilted ? tm_slide(nx) : 0.0f;
        m->tilt_y = m->tilted && flat ? tm_slide(ny) : 0.0f;
        if (m->tilted && !was && m->energy < TM_REARM_E && !m->down && ev == TM_EV_NONE) ev = TM_EV_TILT;
    }
    return ev;
}

// ---- Pokes ----
struct TripPokes {
    uint32_t t[TP_RAPID_N];
    uint8_t  n;
};

// Record a tap at `now` (ms). True when it is the TP_RAPID_N-th inside
// TP_RAPID_MS; the count then starts over.
static inline bool trip_poke_rapid(TripPokes* p, uint32_t now) {
    if (p->n < TP_RAPID_N) p->t[p->n++] = now;
    else {
        memmove(p->t, p->t + 1, sizeof(p->t[0]) * (TP_RAPID_N - 1));
        p->t[TP_RAPID_N - 1] = now;
    }
    if (p->n == TP_RAPID_N && now - p->t[0] <= TP_RAPID_MS) { p->n = 0; return true; }
    return false;
}

static inline bool trip_tap_moved(int dx, int dy) { return dx * dx + dy * dy > TP_MOVE_PX * TP_MOVE_PX; }

// ---- Simulated motion (serial `face sim ...`, and the host test) ----
// Poses: standing upright with the buttons on top (the usual), lying face up,
// face down, or upright rolled by `deg` (+ = right side down). A shake
// overlays a 5 Hz wobble for its duration, then the pose carries on.
enum TmPose : uint8_t { TM_POSE_UPRIGHT = 0, TM_POSE_FLAT, TM_POSE_DOWN, TM_POSE_TILT };
enum TmShake : uint8_t { TM_SHK_NONE = 0, TM_SHK_SMALL, TM_SHK_BIG, TM_SHK_LONG };

static inline uint32_t trip_motion_shake_ms(uint8_t s) {
    return s == TM_SHK_SMALL ? 600 : s == TM_SHK_BIG ? 1200 : s == TM_SHK_LONG ? 2500 : 0;
}

static inline void trip_motion_synth(uint8_t pose, float deg, uint8_t shake, uint32_t shake_t,
                                     float* x, float* y, float* z) {
    const float PI_F = 3.14159265f;
    switch (pose) {
    case TM_POSE_FLAT: *x = 0; *y = 0; *z = 1; break;
    case TM_POSE_DOWN: *x = 0; *y = 0; *z = -1; break;
    case TM_POSE_TILT: {
        const float r = deg * PI_F / 180.0f;
        *x = -sinf(r); *y = -cosf(r); *z = 0;
        break;
    }
    default: *x = 0; *y = -1; *z = 0; break;
    }
    if (shake && shake_t < trip_motion_shake_ms(shake)) {
        // small: a gentle wiggle; big: a hard shake; long: a moderate one, kept up.
        const float amp = shake == TM_SHK_SMALL ? 0.9f : shake == TM_SHK_BIG ? 2.5f : 1.0f;
        const float ph = 2.0f * PI_F * 5.0f * (float)shake_t / 1000.0f;
        *x += amp * sinf(ph);
        *y += amp * 0.3f * sinf(ph + 1.0f);
    }
}

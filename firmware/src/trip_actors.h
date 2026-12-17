#pragma once
// Mini Clawd "actors": small pixel Clawds that do one thing in a strip of the
// screen (a lane, TRIP_ACT_LANE_H tall) and then leave. Drawn through
// trip_pix by the owner, which repaints the union of where an actor was and
// where it is now each frame. State is a few bytes per actor; nothing is
// allocated.
//
// Used by the screensaver (trip_saver.cpp: one actor at a time - walk, peek,
// wave, nap, bullet train) and by the Clawd alarm page (trip_wake.cpp: up to
// three at once, plus sweeping, juggling, fishing, reading and tripping over
// a banana peel).

#include "trip.h"
#if TRIP_BUDDY
#include "trip_pix.h"

#define TRIP_ACT_S      3                     // sprite scale
#define TRIP_ACT_CW     (15 * TRIP_ACT_S)     // Clawd width / height on screen
#define TRIP_ACT_CH     (13 * TRIP_ACT_S)
#define TRIP_ACT_LANE_H 66

enum TripActKind : uint8_t {
    TA_NONE = 0,
    TA_WALK, TA_PEEK, TA_WAVE, TA_SLEEP, TA_TRAIN,          // the screensaver's
    TA_SWEEP, TA_JUGGLE, TA_FISH, TA_READ, TA_TRIP,         // the alarm page's
};
enum TripActHat : uint8_t { TH_NONE = 0, TH_PARTY, TH_CHEF };

struct TripActor {
    uint8_t  kind, hat;
    int8_t   dir;          // +1 faces / moves right
    int16_t  x, lane;      // x of the Clawd; lane = top of its strip
    int16_t  px;           // kind-specific: the banana peel's x (TA_TRIP)
    uint16_t t, len;       // frame, frames in all
    uint16_t t2;           // kind-specific: frame the Clawd reaches the peel (TA_TRIP)
    PixRect  drawn;
};

// Palettes the actors paint with (the owner dims them as it likes).
struct TripActPal {
    uint16_t clawd[10], hat[10], z[10], train[10], prop[10];
};
// pct: 100 = full colour, 75 = the screensaver's dim, 50 = night.
void trip_act_pal(TripActPal* p, int pct);

// Set up `a` for `kind` in `lane` (x, length, direction picked here; the owner
// may move x afterwards for the kinds that stand still).
void    trip_act_begin(TripActor& a, uint8_t kind, int16_t lane, int8_t dir);
// One frame on. False when it is done (the owner then erases a.drawn).
bool    trip_act_step(TripActor& a);
PixRect trip_act_rect(const TripActor& a);
void    trip_act_paint(const PixBand& b, const TripActor& a, const TripActPal& p);
#endif

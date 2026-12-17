// Idle screensaver — see trip_saver.h.
//
// One actor at a time, ~15 fps, drawn through trip_pix into a lane of the
// screen the clock block does not use (so LVGL and our pixels never share an
// area). Each frame repaints the union of where the actor was and where it is
// now. State is a few dozen bytes; nothing is allocated.

#include "trip_saver.h"
#if TRIP_BUDDY

#include <Arduino.h>
#include "trip_internal.h"
#include "trip_data.h"
#include "trip_actors.h"
#include "trip_face.h"
#include "idle.h"
#include "charge_anim.h"
#include "ui.h"

#define SAVER_AFTER_MS      (3UL * 60UL * 1000UL)    // no input this long -> screensaver
#define SAVER_DEEP_AFTER_MS (10UL * 60UL * 1000UL)   // then very dim, no Clawds
#define SAVER_MOVE_MS       (75UL * 1000UL)          // the clock moves (burn-in)
#define FRAME_MS            66
#define LANE_H              TRIP_ACT_LANE_H

static const PixRect SCREEN = {0, 0, 480, 480};

static uint32_t last_input_ms = 0;
static bool     active = false, starting = false, wake_req = false, deep = false;
static screen_t covered = SCREEN_TRIP_HOME;
static uint32_t start_ms = 0, move_ms = 0, next_actor_ms = 0, frame_ms = 0;
static int      slot = 1;

// One actor at a time (trip_actors.h does the moving and the painting).
static TripActor  act = {};
static TripActPal pal;     // dimmed (the clock is dim too)

static bool night_here(void) {
    if (!trip_clock_ok()) return false;
    struct tm tm;
#if HOME_EDITION
    trip_localtime(trip_now(), trip_here_posix(), &tm);
#else
    trip_localtime(trip_now(), g_trip.has_here ? g_trip.here.posix : "", &tm);
#endif
    return tm.tm_hour >= 23 || tm.tm_hour < 7;
}

static inline PixRect R(int x, int y, int w, int h) { return PixRect{(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h}; }

static void paint(const PixBand& b, void*) {
    if (act.kind == TA_NONE || deep) return;
    trip_act_paint(b, act, pal);
}

static void redraw(PixRect old) {
    const PixRect now = trip_act_rect(act);
    if (!pix_present(pix_union(old, now), SCREEN, paint, nullptr)) return;
    act.drawn = now;
}

// ---- Lanes ----
// A strip LANE_H tall above or below the clock block, picked at random.
static bool pick_lane(int16_t* lane) {
    const PixRect box = trip_ui_saver_box();
    int lo[2], hi[2], n = 0;
    if (box.y - 8 - LANE_H >= 12)                 { lo[n] = 12; hi[n] = box.y - 8 - LANE_H; n++; }
    if (box.y + box.h + 8 <= 480 - 12 - LANE_H)   { lo[n] = box.y + box.h + 8; hi[n] = 480 - 12 - LANE_H; n++; }
    if (!n) return false;
    const int k = n == 1 ? 0 : (int)(pix_rand() & 1);
    *lane = (int16_t)pix_rand_range(lo[k], hi[k]);
    return true;
}

static void end_actor(void) {
    if (act.kind != TA_NONE) {
        const PixRect old = act.drawn;
        act.kind = TA_NONE;
        if (!pix_empty(old)) pix_present(old, SCREEN, paint, nullptr);
    }
    act.drawn = R(0, 0, 0, 0);
    next_actor_ms = millis() + (uint32_t)pix_rand_range(2500, 8000);
}

static void start_actor(void) {
    int16_t lane;
    if (!pick_lane(&lane)) { next_actor_ms = millis() + 5000; return; }
    const int8_t dir = (pix_rand() & 1) ? 1 : -1;
    const uint32_t r = pix_rand() % 100;
    uint8_t kind;
    if (r < 7)       kind = TA_TRAIN;              // rare: bullet-train ride-along
    else if (r < 42) kind = TA_WALK;
    else if (r < 65) kind = TA_PEEK;
    else if (r < 84) kind = TA_WAVE;
    else             kind = TA_SLEEP;
    trip_act_begin(act, kind, lane, dir);
    if (kind == TA_WALK || kind == TA_PEEK || kind == TA_WAVE) {
        const uint32_t h = pix_rand() % 100;
        if (h < 7) act.hat = TH_PARTY;
        else if (h < 14) act.hat = TH_CHEF;
    }
}

static void step_actor(void) {
    const PixRect old = act.drawn;
    if (!trip_act_step(act)) { end_actor(); return; }
    redraw(old);
}

// ---- Clock placement ----
static void place(bool fresh) {
    int s = slot;
    if (!fresh) { s = (slot + 1 + (int)(pix_rand() % 2)) % 3; }
    slot = s;
    static const int Y[3] = {24, 165, 306};
    trip_ui_saver_place(pix_rand_range(12, 68), Y[s] + pix_rand_range(-10, 10), deep);
    move_ms = millis();
}

// ---- Public ----

void trip_saver_note_activity(void) { last_input_ms = millis(); }
uint32_t trip_saver_idle_ms(void) { return millis() - last_input_ms; }

bool trip_saver_wake_press(void) {
    last_input_ms = millis();
    if (!active) return false;
    wake_req = true;                       // switch back from the loop, not the input callback
    return true;
}

screen_t trip_resolve_screen(screen_t s) {
    return (s == SCREEN_TRIP_SAVER && !starting) ? covered : s;
}

void trip_note_flush(int x1, int y1, int x2, int y2) { pix_note_flush(x1, y1, x2, y2); }

bool trip_saver_deep(void) { return deep; }

void trip_saver_shown(bool on) {
    if (on == active) return;
    active = on;
    act.kind = TA_NONE;
    act.drawn = R(0, 0, 0, 0);
    if (!on) { wake_req = false; return; }
    start_ms = millis();
    deep = night_here();
    trip_act_pal(&pal, 75);
    slot = (int)(pix_rand() % 3);
    if (!trip_face_saver_mode()) place(true);
    next_actor_ms = millis() + 2500;
    PixRect r;
    pix_take_flushed(&r);
    Serial.printf("saver: on (covers screen %d)%s\n", (int)covered, deep ? " deep" : "");
}

void trip_saver_tick(void) {
    const uint32_t now = millis();
    if (wake_req) {
        wake_req = false;
        if (active) ui_show_screen(covered);
        return;
    }
    if (!active) {
        if (now - last_input_ms < SAVER_AFTER_MS) return;
        const screen_t cur = ui_get_current_screen();
        const bool page = cur == SCREEN_TRIP_HOME || cur == SCREEN_TRIP_MSGS || cur == SCREEN_TRIP_ITIN ||
                          cur == SCREEN_USAGE || cur == SCREEN_TRIP_GAME || cur == SCREEN_TRIP_PHRASE ||
                          cur == SCREEN_TRIP_RECAP || cur == SCREEN_TRIP_MAP ||
                          cur == SCREEN_HOME_TIDES || cur == SCREEN_HOME_FISH ||
                          cur == SCREEN_HOME_SID;
        if (!page || idle_is_asleep() || charge_anim_is_active() || ui_pair_overlay_active()) return;
        covered = cur;
        starting = true;
        ui_show_screen(SCREEN_TRIP_SAVER);
        starting = false;
        return;
    }
    if (ui_get_current_screen() != SCREEN_TRIP_SAVER) return;
    if (trip_face_saver_mode()) {                  // the Face is the saver: it animates itself
        if (!deep && (now - start_ms >= SAVER_DEEP_AFTER_MS || night_here())) deep = true;   // sleepy eyes
        return;
    }

    // Very dim at night or after a while.
    if (!deep && (now - start_ms >= SAVER_DEEP_AFTER_MS || night_here())) {
        end_actor();
        deep = true;
        place(false);
        Serial.println("saver: deep dim");
        return;
    }
    if (act.kind == TA_NONE && now - move_ms >= SAVER_MOVE_MS) place(false);
    // Nothing to do with LVGL's flushes: the actor lives outside the clock
    // block and is redrawn every frame anyway.
    PixRect fl;
    pix_take_flushed(&fl);
    if (deep) return;

    if (!pix_can_draw()) return;
    if (now - frame_ms < FRAME_MS) return;
    frame_ms = now;
    if (act.kind == TA_NONE) {
        if ((int32_t)(now - next_actor_ms) >= 0) start_actor();
        if (act.kind != TA_NONE) redraw(R(0, 0, 0, 0));
        return;
    }
    step_actor();
}

#endif  // TRIP_BUDDY

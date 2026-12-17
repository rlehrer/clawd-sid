// Trip Buddy "Clawd Face". See trip_face.h.
//
// Two eyes of square "pixels" (16 px pitch, 14 px blocks) in Clawd orange on
// black, painted straight to the panel with trip_pix: each frame repaints only
// the union of where the eyes were and where they are now, in bands of the
// splash strip buffer. The status word is an LVGL label (its own area, below
// the eyes), faded with an lv_anim on its opacity.
//
// Reactions (pokes and motion; detection and thresholds in trip_motion.h):
//   poke an eye        that eye blinks shut, then squints; "Hey!"
//   3 taps in 2 s      grumpy slanted lids "Hmph!", then a bouncing ^ ^ "Hehe"
//   tap / drag         the eyes look at the finger (and hold the look 1.5 s)
//   small shake        wobbly eyes, "Whoa..."
//   big / long shake   spinning spiral eyes, "Bleh" for 3.5 s
//   tilt               the eyes slide toward the low side
//   face down 2 s      closed eyes, "Zzz", until turned back up
// The accelerometer is on (and read at 25 Hz) only while the face is shown,
// on the page or as the screensaver, and not while the panel is dark.
#if TRIP_BUDDY

#include "trip_face.h"

#include <Arduino.h>
#include <Preferences.h>
#include "trip_internal.h"
#include "trip_data.h"
#include "trip_logic.h"
#include "trip_motion.h"
#include "trip_pix.h"
#include "trip_sprites.h"
#include "trip_voice.h"
#include "trip_saver.h"
#include "hal/imu_hal.h"
#include "chime.h"
#include "idle.h"
#include "ui.h"
#include "theme.h"

#define BLK       16          // block pitch
#define BLK_IN    14          // drawn block (2 px gap = the pixel look)
#define EYE_DX    92          // eye centre from the screen centre
#define EYE_CY    200
#define LOOK_X    48          // furthest glance
#define LOOK_Y    36
#define TILT_X    60          // furthest slide when tilted
#define TILT_Y    40
#define WOB_PX    6           // wobble / bounce amplitude
#define SHIFT_PX  8           // anti burn-in: whole face moves up to this, once a minute
#define FRAME_MS  50
#define WORD_Y    392

// Reaction lengths.
#define R_POKE_MS     900
#define R_GRUMPY_MS   1300
#define R_GIGGLE_MS   1600
#define R_WOBBLE_MS   1500
#define R_DIZZY_MS    3500
#define R_WAKING_MS   600     // still shut a moment after being turned up
#define LOOK_HOLD_MS  1500    // a tap's look lasts this long
#define SLIDE_CUE_MS  2500    // at most one slide sound per this
#define ACC_SETTLE_MS 150     // skip samples right after switching the accel on

enum Mood : uint8_t { M_NORMAL = 0, M_HAPPY, M_SQUINT, M_SLEEPY, M_WIDE, M_GRUMPY, M_DIZZY, M_CLOSED };

// Reactions, in rank order: a reaction only replaces one of the same or a lower rank.
enum React : uint8_t { R_NONE = 0, R_POKE, R_GRUMPY, R_GIGGLE, R_WOBBLE, R_DIZZY, R_WAKING, R_ASLEEP };
static const uint8_t RANK[] = {0, 1, 2, 2, 3, 4, 5, 6};
static const char* const RNAME[] = {"none", "poke", "grumpy", "giggle", "wobble", "dizzy", "waking", "asleep"};

struct FaceFrame {            // everything that decides the pixels
    int16_t x, y;             // left eye top-left (before its own offset)
    uint8_t w, h, mood, spin;
    uint8_t lid[2];           // per eye
    int8_t  ox[2], oy[2];     // per-eye offset (wobble, bounce)
    uint16_t col;
    int16_t gap;              // left eye left -> right eye left
};

static lv_obj_t* f_word = nullptr;
static bool      up = false, saver = false, sv_mode = false;
static FaceFrame drawn;
static bool      drawn_ok = false;
static uint32_t  frame_ms = 0;

// Eye motion: current / target glance offset (px) and the timers.
static int       gx = 0, gy = 0, tx = 0, ty = 0;
static bool      touching = false;
static uint32_t  glance_at = 0, blink_at = 0, blink_t0 = 0, mood_until = 0, shift_at = 0;
static uint8_t   idle_mood = M_NORMAL;
static int       sx = 0, sy = 0;           // burn-in shift

// Touch: where the finger went down and whether it has dragged.
static int16_t   down_x = 0, down_y = 0;
static bool      moved = false;
static TripPokes pokes;

// Reactions + motion.
static uint8_t   react = R_NONE, react_eye = 0;
static uint32_t  react_t0 = 0, react_until = 0;
static TripMotion mot;
static bool      acc_ok = false;
static uint32_t  imu_at = 0, slide_cue_at = 0;
static float     acc_x = 0, acc_y = 0, acc_z = 0;
static bool      acc_have = false;
static uint32_t  dump_until = 0, dump_at = 0;
// Simulated motion (serial `face sim ...`): replaces the accelerometer.
static bool      sim_on = false;
static uint8_t   sim_pose = TM_POSE_UPRIGHT, sim_shake = TM_SHK_NONE;
static float     sim_deg = 0;
static uint32_t  sim_t0 = 0;

// Context.
static uint32_t  msg_until = 0;
static int       last_unread = -1, last_texts = -1;

// Status word.
static const char* const WORDS[] = {
    "Clauding...", "Canoodling...", "Bopping...", "Pondering...", "Noodling...",
    "Tinkering...", "Percolating...", "Doodling...", "Mulling...", "Puttering...",
#if HOME_EDITION
    "Dreaming of fish...", "Checking the tides...", "Thinking about bait...",
#endif
};
static char      word_cur[48] = "";
static bool      word_on = false;
static uint32_t  word_next = 0, word_off_at = 0;
static uint32_t  say_until = 0;
static char      say_buf[48] = "";

// ---- Settings ----
bool trip_face_saver_mode(void) { return sv_mode; }
void trip_face_set_saver_mode(bool on) {
    sv_mode = on;
    Preferences p;
    p.begin("trip", false);
    p.putBool("face_sv", on);
    p.end();
}
void trip_face_load_settings(void) {
    Preferences p;
    p.begin("trip", true);
    sv_mode = p.getBool("face_sv", false);
    p.end();
}

// ---- Status word ----
static void opa_cb(void* o, int32_t v) { lv_obj_set_style_opa((lv_obj_t*)o, (lv_opa_t)v, 0); }

static void word_fade(bool in) {
    if (!f_word) return;
    lv_anim_delete(f_word, opa_cb);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, f_word);
    lv_anim_set_exec_cb(&a, opa_cb);
    const int32_t top = saver ? 150 : LV_OPA_COVER;
    lv_anim_set_values(&a, in ? 0 : top, in ? top : 0);
    lv_anim_set_duration(&a, 600);
    lv_anim_start(&a);
    word_on = in;
}

static void word_set(const char* w, bool fade_in) {
    if (strcmp(word_cur, w)) {
        strlcpy(word_cur, w, sizeof(word_cur));
        lv_label_set_text(f_word, word_cur);
    }
    if (fade_in && !word_on) word_fade(true);
}

void trip_face_say(const char* text, uint32_t ms) {
    strlcpy(say_buf, text, sizeof(say_buf));
    say_until = millis() + ms;
    if (!say_until) say_until = 1;
}

void trip_face_build(lv_obj_t* page, const lv_font_t* font) {
    lv_obj_set_style_bg_color(page, lv_color_black(), 0);
    f_word = lv_label_create(page);
    lv_obj_set_style_text_font(f_word, font, 0);
    lv_obj_set_style_text_color(f_word, THEME_ACCENT, 0);
    lv_obj_set_style_text_align(f_word, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_width(f_word, 440);
    lv_obj_set_pos(f_word, 20, WORD_Y);
    lv_obj_set_style_opa(f_word, LV_OPA_TRANSP, 0);
    lv_label_set_text(f_word, "");
    lv_obj_clear_flag(f_word, LV_OBJ_FLAG_CLICKABLE);
}

// ---- Context ----
static bool night(void) {
    if (!trip_clock_ok()) return false;
    struct tm tm;
    trip_localtime(trip_now(), trip_here_posix(), &tm);
    return tm.tm_hour >= 22 || tm.tm_hour < 7;
}

void trip_face_poke_message(void) { msg_until = millis() + 8000; }

#if HOME_EDITION
// Home edition: no printer, messages, texts or voice.
static bool printing(void) { return false; }
#define FACE_UNREAD() 0
#define FACE_TEXTS()  0
#else
static bool printing(void) {
    const TripPrinter& p = g_trip.printer;
    return p.has && p.state == TPS_PRINTING;
}
#define FACE_UNREAD() trip_unread()
#define FACE_TEXTS()  (g_trip.has_texts ? g_trip.texts_unread : 0)
#endif

// Reaction sounds: quiet hours where Rick is, like the chirp and the game.
static void face_sound(int cue) {
    if (cue < 0) return;
    if (trip_clock_ok()) {
        struct tm tm;
        trip_localtime(trip_now(), trip_here_posix(), &tm);
        if (trip_quiet_hour(tm.tm_hour)) return;
    }
    chime_play_cue((chime_cue_t)cue);
}

// ---- Reactions ----
static bool react_start(uint8_t r, uint32_t ms, const char* word, int cue) {
    if (react != R_NONE && RANK[r] < RANK[react]) return false;
    const uint32_t now = millis();
    react = r;
    react_t0 = now;
    react_until = now + ms;
    blink_t0 = 0;
    if (word) trip_face_say(word, ms);
    else if (r == R_ASLEEP) say_until = 0;       // "Zzz" takes over at once
    face_sound(cue);
    Serial.printf("face: %s\n", RNAME[r]);
    return true;
}

static void react_update(uint32_t now) {
    if (react == R_NONE || react == R_ASLEEP || (int32_t)(now - react_until) < 0) return;
    const uint8_t was = react;
    react = R_NONE;
    if (was == R_GRUMPY) react_start(R_GIGGLE, R_GIGGLE_MS, "Hehe", CHIME_CUE_FACE_GIGGLE);
    else if (was == R_WAKING) {
        trip_face_say("Oh, hi!", 1500);
        face_sound(CHIME_CUE_FACE_WAKE);
        blink_at = now + 300;                   // a blink to wake up properly
        Serial.println("face: awake");
    }
}

static void on_motion(TmEvent ev, uint32_t now) {
    switch (ev) {
    case TM_EV_FACE_DOWN: react_start(R_ASLEEP, 0, nullptr, CHIME_CUE_FACE_SLEEP); break;
    case TM_EV_FACE_UP:
        if (react == R_ASLEEP) { react = R_NONE; react_start(R_WAKING, R_WAKING_MS, nullptr, -1); }
        break;
    case TM_EV_SHAKE_SMALL: react_start(R_WOBBLE, R_WOBBLE_MS, "Whoa...", CHIME_CUE_FACE_WOBBLE); break;
    case TM_EV_SHAKE_BIG:   react_start(R_DIZZY, R_DIZZY_MS, "Bleh", CHIME_CUE_FACE_DIZZY); break;
    case TM_EV_TILT:
        if (react == R_NONE && (int32_t)(now - slide_cue_at) >= 0) {
            slide_cue_at = now + SLIDE_CUE_MS;
            face_sound(CHIME_CUE_FACE_SLIDE);
        }
        break;
    default: break;
    }
}

static void motion_poll(uint32_t now) {
    if ((int32_t)(now - imu_at) < 0) return;
    imu_at = now + TM_SAMPLE_MS;
    float x, y, z;
    if (sim_on) {
        trip_motion_synth(sim_pose, sim_deg, sim_shake, now - sim_t0, &x, &y, &z);
    } else {
        if (!acc_ok || idle_is_asleep()) return;          // nothing to read / panel dark
        if (!imu_hal_read_accel(&x, &y, &z)) return;
        if (x * x + y * y + z * z < 0.04f) return;        // no conversion yet (all ~0)
    }
    acc_x = x; acc_y = y; acc_z = z;
    acc_have = true;
    on_motion(trip_motion_step(&mot, x, y, z), now);

    if (dump_until && (int32_t)(now - dump_until) >= 0) dump_until = 0;
    if (dump_until && (int32_t)(now - dump_at) >= 0) {
        dump_at = now + 100;
        Serial.printf("ACC x=%+.2f y=%+.2f z=%+.2f |a|=%.2f grav=(%+.2f %+.2f %+.2f) dyn=%.2f e=%.2f "
                      "tilt=(%+.2f %+.2f) down=%d react=%s src=%s\n",
                      x, y, z, sqrtf(x * x + y * y + z * z), mot.gx, mot.gy, mot.gz, mot.dyn, mot.energy,
                      mot.tilt_x, mot.tilt_y, mot.down, RNAME[react], sim_on ? "sim" : "imu");
    }
}

// ---- Eyes ----
// 7x7 spiral for the dizzy eyes, turned a quarter each step.
static const char* const SPIRAL[7] = {
    "#######", "......#", "#####.#", "#...#.#", "#.###.#", "#.....#", "#######",
};

static bool spiral_on(int r, int c, int k, bool mirror) {
    if (mirror) c = 6 - c;
    int sr = r, sc = c;
    switch (k & 3) {
    case 1: sr = 6 - c; sc = r; break;
    case 2: sr = 6 - r; sc = 6 - c; break;
    case 3: sr = c; sc = 6 - r; break;
    default: break;
    }
    return SPIRAL[sr][sc] == '#';
}

static bool block_on(const FaceFrame& f, int e, int r, int c) {
    if (f.mood == M_HAPPY) {                         // a little arch per eye: ^ ^
        const int r0 = f.h / 2 - 1;
        if (r == r0) return c > 0 && c < f.w - 1;
        if (r == r0 + 1 || r == r0 + 2) return c == 0 || c == f.w - 1;
        return false;
    }
    if (f.mood == M_CLOSED) {                        // asleep: a little u per eye
        if (r == f.h - 3) return c == 0 || c == f.w - 1;
        if (r == f.h - 2) return c > 0 && c < f.w - 1;
        return false;
    }
    if (f.mood == M_DIZZY) return spiral_on(r, c, e ? (4 - f.spin) & 3 : f.spin, e == 1);
    int lid = f.lid[e];
    if (f.mood == M_GRUMPY) {                        // lids slant down toward the nose
        const int inner = e == 0 ? c : f.w - 1 - c;
        const int g = 1 + inner * 4 / (f.w - 1);
        if (g > lid) lid = g;
    }
    if (r < lid) return false;
    const bool edge_c = c == 0 || c == f.w - 1;
    if (edge_c && r == f.h - 1) return false;       // rounded bottom corners
    if (edge_c && r == lid && lid == 0) return false;   // and top, when wide open
    return true;
}

static void paint(const PixBand& b, void* ctx) {
    const FaceFrame& f = *(const FaceFrame*)ctx;
    for (int e = 0; e < 2; e++) {
        const int ex = f.x + e * f.gap + f.ox[e];
        for (int r = 0; r < f.h; r++) {
            const int y = f.y + f.oy[e] + r * BLK;
            if (y + BLK <= b.y || y >= b.y + b.h) continue;
            for (int c = 0; c < f.w; c++)
                if (block_on(f, e, r, c)) pix_fill(b, ex + c * BLK + 1, y + 1, BLK_IN, BLK_IN, f.col);
        }
    }
}

static PixRect eye_rect(const FaceFrame& f, int e) {
    return PixRect{(int16_t)(f.x + e * f.gap + f.ox[e]), (int16_t)(f.y + f.oy[e]),
                   (int16_t)(f.w * BLK), (int16_t)(f.h * BLK)};
}

static PixRect frame_rect(const FaceFrame& f) { return pix_union(eye_rect(f, 0), eye_rect(f, 1)); }

// Which eye (0 left, 1 right) is at (x, y), with some slack; -1 = neither.
static int eye_at(int x, int y) {
    FaceFrame d = drawn;
    if (!drawn_ok) {                                 // not painted yet: where they will be
        memset(&d, 0, sizeof(d));
        d.w = 5; d.h = 8; d.gap = EYE_DX * 2;
        d.x = (int16_t)(240 - EYE_DX - d.w * BLK / 2); d.y = (int16_t)(EYE_CY - d.h * BLK / 2);
    }
    for (int e = 0; e < 2; e++) {
        const PixRect r = eye_rect(d, e);
        if (x >= r.x - TP_EYE_PAD && x < r.x + r.w + TP_EYE_PAD && y >= r.y - TP_EYE_PAD && y < r.y + r.h + TP_EYE_PAD)
            return e;
    }
    return -1;
}

static int approach(int cur, int target) {
    const int d = target - cur;
    if (!d) return cur;
    int step = d / 3;
    if (!step) step = d > 0 ? 1 : -1;
    return cur + step;
}

void trip_face_show(bool as_saver) {
    up = true;
    saver = as_saver;
    drawn_ok = false;
    gx = gy = tx = ty = 0;
    touching = false;
    moved = false;
    memset(&pokes, 0, sizeof(pokes));
    react = R_NONE;
    const uint32_t now = millis();
    blink_at = now + pix_rand_range(2000, 6000);
    glance_at = now + pix_rand_range(1500, 4000);
    shift_at = now + 60000;
    word_next = now + 1500;
    word_on = false;
    word_cur[0] = '\0';
    if (f_word) {
        lv_anim_delete(f_word, opa_cb);
        lv_obj_set_style_opa(f_word, LV_OPA_TRANSP, 0);
        lv_label_set_text(f_word, "");
    }
    last_unread = FACE_UNREAD();
    last_texts = FACE_TEXTS();
    trip_motion_reset(&mot);
    acc_ok = imu_hal_accel_enable(true);
    imu_at = now + ACC_SETTLE_MS;
    PixRect fl;
    pix_take_flushed(&fl);
}

void trip_face_hide(void) {
    up = false;
    touching = false;
    react = R_NONE;
    imu_hal_accel_enable(false);
    acc_ok = false;
    if (f_word) lv_anim_delete(f_word, opa_cb);
}

void trip_face_touch(bool down, int x, int y) {
    if (saver) return;
    if (down && !touching) { down_x = (int16_t)x; down_y = (int16_t)y; moved = false; }
    if (down && !moved && trip_tap_moved(x - down_x, y - down_y)) {
        moved = true;                                // a drag: the eyes follow
        face_sound(CHIME_CUE_FACE_LOOK);
    }
    touching = down;
    if (!down) { glance_at = millis() + (moved ? 800 : LOOK_HOLD_MS); return; }
    int ax = (x - 240) * LOOK_X / 200, ay = (y - EYE_CY) * LOOK_Y / 200;
    tx = ax < -LOOK_X ? -LOOK_X : ax > LOOK_X ? LOOK_X : ax;
    ty = ay < -LOOK_Y ? -LOOK_Y : ay > LOOK_Y ? LOOK_Y : ay;
}

static bool tap_at(int x, int y, uint32_t now) {
    if (react == R_ASLEEP || react == R_WAKING) return true;   // nothing to poke
    const int eye = eye_at(x, y);
    if (trip_poke_rapid(&pokes, now)) {
        if (react_start(R_GRUMPY, R_GRUMPY_MS, "Hmph!", CHIME_CUE_FACE_GRUMPY)) return true;
    }
    if (eye >= 0) {
        if (RANK[R_POKE] >= RANK[react] && react_start(R_POKE, R_POKE_MS, "Hey!", CHIME_CUE_FACE_POKE))
            react_eye = (uint8_t)eye;
        return true;
    }
    // Elsewhere: something unread -> the caller opens it (as before).
    if (FACE_UNREAD() > 0 || FACE_TEXTS() > 0) return false;
    glance_at = now + LOOK_HOLD_MS;                  // the eyes already turned to the finger
    face_sound(CHIME_CUE_FACE_LOOK);
    return true;
}

bool trip_face_tap(void) {
    if (!up || saver) return false;
    if (moved) return true;                          // that was a drag, not a tap
    return tap_at(down_x, down_y, millis());
}

void trip_face_tick(void) {
    if (!up) return;
    const uint32_t now = millis();
    motion_poll(now);
    react_update(now);
    const bool asleep = react == R_ASLEEP || react == R_WAKING;

    // What is going on: decides the mood, the look and the word.
    const int unread = FACE_UNREAD();
    const int texts = FACE_TEXTS();
    if (unread > last_unread || texts > last_texts) trip_face_poke_message();
    last_unread = unread;
    last_texts = texts;
#if HOME_EDITION
    const bool listening = false, thinking = false;
#else
    TripVoiceView v;
    trip_voice_view(&v);
    const bool listening = v.state == TV_RECORDING;
    const bool thinking = v.state == TV_SENDING || trip_voice_awaiting_reply();
#endif
    const bool msg = msg_until && (int32_t)(now - msg_until) < 0;
    if (!msg) msg_until = 0;
    const bool sleepy = night() || (saver && trip_saver_deep());

    const char* fixed = nullptr;
    char tmp[48];
    (void)tmp;
    if (say_until && (int32_t)(now - say_until) < 0) fixed = say_buf;
    else if (say_until) say_until = 0;
    if (!fixed) {
        if (asleep)        fixed = "Zzz";
        else if (listening) fixed = "Listening...";
        else if (thinking) fixed = "Thinking...";
        else if (msg)      fixed = unread > 0 || texts > 0 ? "Ooh, a message!" : nullptr;
        else if (sleepy)   fixed = "zzz";
    }

    int want_x = tx, want_y = ty;
    uint8_t mood = idle_mood;
    if (mood_until && (int32_t)(now - mood_until) >= 0) { idle_mood = mood = M_NORMAL; mood_until = 0; }
    if (listening)      { want_x = 0;   want_y = -LOOK_Y; mood = M_NORMAL; }
    else if (thinking)  { want_x = -LOOK_X * 2 / 3; want_y = -LOOK_Y; mood = M_NORMAL; }
    else if (msg)       { mood = M_WIDE; }
    else if (sleepy && !touching) { mood = M_SLEEPY; want_x = 0; want_y = LOOK_Y / 3; }

    // Idle glances (not while a finger leads the eyes).
    if (!touching && (int32_t)(now - glance_at) >= 0) {
        glance_at = now + pix_rand_range(1500, 5000);
        const int pick = (int)(pix_rand() % 10);
        if (pick < 4) { tx = 0; ty = 0; }
        else { tx = pix_rand_range(-LOOK_X, LOOK_X); ty = pix_rand_range(-LOOK_Y, LOOK_Y / 2); }
        if (!listening && !thinking && !msg && !sleepy && react == R_NONE && pix_rand() % 8 == 0) {
            idle_mood = (pix_rand() & 1) ? M_HAPPY : M_SQUINT;
            mood_until = now + pix_rand_range(1500, 3000);
        }
    }
    if (!listening && !thinking) { want_x = touching || !sleepy ? tx : want_x; want_y = touching || !sleepy ? ty : want_y; }

    // Reactions win over the context for their short time.
    const uint32_t rt = now - react_t0;
    int8_t ox[2] = {0, 0}, oy[2] = {0, 0};
    uint8_t spin = 0;
    static const int8_t WOB[8] = {0, 4, 6, 4, 0, -4, -6, -4};
    switch (react) {
    case R_GRUMPY: mood = M_GRUMPY; break;
    case R_GIGGLE:
        mood = M_HAPPY;
        oy[0] = oy[1] = (int8_t)((rt / 100) & 1 ? -WOB_PX : 0);
        break;
    case R_WOBBLE: {
        const int i = (int)(rt / FRAME_MS);
        const int amp = rt < R_WOBBLE_MS * 2 / 3 ? 2 : 1;    // calms down at the end
        ox[0] = (int8_t)(WOB[i & 7] * amp / 2);       oy[0] = (int8_t)(WOB[(i + 2) & 7] * amp / 2);
        ox[1] = (int8_t)(WOB[(i + 4) & 7] * amp / 2); oy[1] = (int8_t)(WOB[(i + 6) & 7] * amp / 2);
        if (mood != M_WIDE) mood = M_NORMAL;
        break;
    }
    case R_DIZZY:
        mood = M_DIZZY;
        spin = (uint8_t)((rt / 110) & 3);
        want_x = 0; want_y = 0;
        break;
    case R_WAKING:
    case R_ASLEEP:
        mood = M_CLOSED;
        want_x = 0; want_y = LOOK_Y / 3;
        break;
    case R_POKE:
        if (mood == M_HAPPY || mood == M_SQUINT || mood == M_SLEEPY) mood = M_NORMAL;
        break;
    default: break;
    }
    // Tilt: the eyes slide toward the low side (a finger still leads them).
    if (mot.tilted && !touching && react != R_DIZZY && !asleep) {
        want_x = (int)(mot.tilt_x * TILT_X);
        want_y = mot.tilt_y != 0.0f ? (int)(mot.tilt_y * TILT_Y) : want_y;
    }

    // Anti burn-in: the whole face moves a few px once a minute.
    if ((int32_t)(now - shift_at) >= 0) {
        shift_at = now + 60000;
        sx = pix_rand_range(-SHIFT_PX, SHIFT_PX);
        sy = pix_rand_range(-SHIFT_PX, SHIFT_PX);
        if (f_word) lv_obj_set_pos(f_word, 20 + sx, WORD_Y + sy);
    }

    // Status word: a context word stays; otherwise one every 6-12 s, ~3.5 s up.
    if (fixed) {
        word_set(fixed, true);
        word_off_at = 0;
        word_next = now + pix_rand_range(4000, 8000);
    } else {
        if (word_on && (!word_off_at || (int32_t)(now - word_off_at) >= 0)) {
            word_fade(false);
            word_off_at = 0;
        }
        if (!word_on && (int32_t)(now - word_next) >= 0) {
            const char* w = WORDS[pix_rand() % (sizeof(WORDS) / sizeof(WORDS[0]))];
#if !HOME_EDITION
            if (printing() && pix_rand() % 3 == 0) {
                snprintf(tmp, sizeof(tmp), "Watching the printer... %d%%",
                         g_trip.printer.pct < 0 ? 0 : g_trip.printer.pct);
                w = tmp;
            }
#endif
            word_set(w, true);
            word_off_at = now + 3500;
            word_next = now + pix_rand_range(6000, 12000);
        }
    }

    // LVGL repainted part of the face (page shown, banner closed): repaint it.
    PixRect fl;
    if (pix_take_flushed(&fl) && drawn_ok && pix_overlap(fl, frame_rect(drawn))) drawn_ok = false;
    if (trip_ui_banner_visible()) return;          // the banner floats over the eyes
    if (now - frame_ms < FRAME_MS || !pix_can_draw()) return;
    frame_ms = now;

    gx = approach(gx, want_x);
    gy = approach(gy, want_y);

    // Blink every 2-6 s: lid down over 3 frames, up over 3.
    FaceFrame f;
    memset(&f, 0, sizeof(f));                      // compared with memcmp
    f.w = mood == M_DIZZY ? 7 : mood == M_WIDE ? 6 : 5;
    f.h = mood == M_DIZZY ? 7 : mood == M_WIDE ? 10 : 8;
    f.mood = mood;
    f.spin = spin;
    uint8_t lid = mood == M_SQUINT ? f.h - 3 : mood == M_SLEEPY ? f.h / 2 : 0;
    const bool can_blink = mood != M_HAPPY && mood != M_DIZZY && mood != M_CLOSED && mood != M_GRUMPY;
    if (!blink_t0 && (int32_t)(now - blink_at) >= 0 && can_blink) blink_t0 = now;
    if (blink_t0) {
        const uint32_t t = now - blink_t0;
        static const uint8_t curve[] = {40, 80, 100, 100, 70, 30};   // % of the way shut
        const uint32_t i = t / 45;
        if (i >= sizeof(curve)) {
            blink_t0 = 0;
            blink_at = now + (sleepy ? pix_rand_range(4000, 9000) : pix_rand_range(2000, 6000));
        } else if (can_blink) {
            const int shut = (f.h - 1) * curve[i] / 100;
            if (shut > lid) lid = (uint8_t)shut;
        }
    }
    f.lid[0] = f.lid[1] = lid;
    if (react == R_POKE) f.lid[react_eye] = (uint8_t)(rt < 160 ? f.h - 1 : f.h - 3);   // shut, then squint
    memcpy(f.ox, ox, sizeof(ox));
    memcpy(f.oy, oy, sizeof(oy));
    f.gap = EYE_DX * 2;
    f.x = (int16_t)(240 - EYE_DX - f.w * BLK / 2 + gx + sx);
    f.y = (int16_t)(EYE_CY - f.h * BLK / 2 + gy + sy);
    uint16_t col = CLAWD_PAL[1];
    if (saver) col = pix_half(col) + pix_half(pix_half(col));   // ~75 %
    if (sleepy || asleep) col = pix_half(col);
    f.col = col;

    if (drawn_ok && !memcmp(&f, &drawn, sizeof(f))) return;
    PixRect r = frame_rect(f);
    if (drawn_ok) r = pix_union(r, frame_rect(drawn));
    else {
        // First frame: clear everywhere the eyes can ever be.
        const int mx = TILT_X + WOB_PX + SHIFT_PX, my = TILT_Y + WOB_PX + SHIFT_PX;
        r = pix_union(r, PixRect{(int16_t)(240 - EYE_DX - 4 * BLK - mx), (int16_t)(EYE_CY - 5 * BLK - my),
                                 (int16_t)(2 * (EYE_DX + 4 * BLK + mx)), (int16_t)(2 * (5 * BLK + my))});
    }
    static FaceFrame paint_f;
    paint_f = f;
    if (pix_present(r, PixRect{0, 0, 480, (int16_t)(WORD_Y - 8)}, paint, &paint_f)) {
        drawn = f;
        drawn_ok = true;
    }
}

// ---- Serial: live accel + simulated reactions (no hardware needed) ----
static void need_face(void) {
    if (!up) ui_show_screen(SCREEN_TRIP_FACE);
}

static void sim_begin(void) {
    if (!sim_on) { sim_on = true; trip_motion_reset(&mot); }
    sim_shake = TM_SHK_NONE;
}

bool trip_face_serial(const char* line) {
    if (strncmp(line, "face ", 5)) return false;
    const char* a = line + 5;
    const uint32_t now = millis();

    if (!strncmp(a, "accel", 5)) {
        int s = 10;
        if (a[5]) s = atoi(a + 5);
        if (s <= 0) { dump_until = 0; Serial.println("FACE_ACCEL off"); return true; }
        need_face();
        dump_until = now + (uint32_t)s * 1000;
        dump_at = now;
        Serial.printf("FACE_ACCEL %d s, 10 lines/s (src=%s, accel %s). Screen frame: +x right, +y down, "
                      "+z out of the screen; at rest the reading points up.\n",
                      s, sim_on ? "sim" : "imu", acc_ok ? "on" : "unavailable");
        if (acc_have) Serial.printf("ACC last x=%+.2f y=%+.2f z=%+.2f\n", acc_x, acc_y, acc_z);
        return true;
    }
    if (!strncmp(a, "poke", 4) && (a[4] == '\0' || a[4] == ' ')) {
        need_face();
        const int e = a[4] == ' ' && a[5] == 'r' ? 1 : 0;
        const int x = 240 + (e ? EYE_DX : -EYE_DX);
        trip_face_touch(true, x, EYE_CY);
        trip_face_touch(false, 0, 0);
        tap_at(x, EYE_CY, now);
        Serial.printf("FACE_POKE %s eye\n", e ? "right" : "left");
        return true;
    }
    if (!strcmp(a, "pokes")) {
        need_face();
        for (int i = 0; i < TP_RAPID_N; i++) tap_at(240 - EYE_DX, EYE_CY, now + (uint32_t)i * 300);
        Serial.println("FACE_POKES (grumpy, then giggle)");
        return true;
    }
    if (!strncmp(a, "tap ", 4)) {
        int x = 0, y = 0;
        if (sscanf(a + 4, "%d %d", &x, &y) != 2 || x < 0 || x >= 480 || y < 0 || y >= 480) {
            Serial.println("FACE_ERR usage: face tap X Y (0-479)");
            return true;
        }
        need_face();
        trip_face_touch(true, x, y);
        trip_face_touch(false, 0, 0);
        const bool used = tap_at(x, y, now);
        Serial.printf("FACE_TAP %d %d%s\n", x, y, used ? "" : " (unread: the page would open Chat/Texts)");
        return true;
    }
    if (!strncmp(a, "sim", 3)) {
        const char* s = a[3] == ' ' ? a + 4 : a + 3;
        if (!strcmp(s, "off")) {
            sim_on = false;
            trip_motion_reset(&mot);
            Serial.println("FACE_SIM off (real accelerometer)");
            return true;
        }
        need_face();
        if (!strcmp(s, "level") || !strcmp(s, "up")) { sim_begin(); sim_pose = TM_POSE_UPRIGHT; }
        else if (!strcmp(s, "flat"))                 { sim_begin(); sim_pose = TM_POSE_FLAT; }
        else if (!strcmp(s, "down"))                 { sim_begin(); sim_pose = TM_POSE_DOWN; }
        else if (!strncmp(s, "tilt", 4)) {
            const float d = s[4] ? (float)atof(s + 4) : 25.0f;
            if (d < -90 || d > 90) { Serial.println("FACE_ERR usage: face sim tilt <deg -90..90> (+ = right side down)"); return true; }
            sim_begin();
            sim_pose = TM_POSE_TILT;
            sim_deg = d;
        } else if (!strncmp(s, "shake", 5)) {
            const char* k = s[5] == ' ' ? s + 6 : s + 5;
            const uint8_t sh = !strcmp(k, "big") ? TM_SHK_BIG : !strcmp(k, "long") ? TM_SHK_LONG : TM_SHK_SMALL;
            const uint8_t pose = sim_on ? sim_pose : TM_POSE_UPRIGHT;
            sim_begin();
            sim_pose = pose;
            sim_shake = sh;
            sim_t0 = now;
        } else {
            Serial.println("FACE_ERR usage: face sim level|flat|down|tilt <deg>|shake [big|long]|off");
            return true;
        }
        Serial.printf("FACE_SIM %s (replaces the accelerometer until `face sim off`)\n", s);
        return true;
    }
    if (!strcmp(a, "motion")) {
        Serial.printf("FACE_MOTION up=%d saver=%d accel=%s sim=%d react=%s grav=(%+.2f %+.2f %+.2f) e=%.2f "
                      "tilted=%d tilt=(%+.2f %+.2f) down=%d\n",
                      up, saver, acc_ok ? "on" : "n/a", sim_on, RNAME[react], mot.gx, mot.gy, mot.gz,
                      mot.energy, mot.tilted, mot.tilt_x, mot.tilt_y, mot.down);
        Serial.printf("FACE_THRESH shake small e>=%.1f (+%d of 20 samples >%.2f g) big e>=%.1f or %d ms; "
                      "tilt on>%.2f off<%.2f full %.2f; down z<%.2f still<%.2f g for %d ms, up z>%.2f; "
                      "rapid %d taps/%d ms\n",
                      TM_SMALL_E, TM_ACTIVE_MIN, TM_ACTIVE_G, TM_BIG_E, TM_LONG_MS, TM_TILT_ON, TM_TILT_OFF,
                      TM_TILT_FULL, TM_DOWN_Z, TM_STILL_G, TM_DOWN_MS, TM_UP_Z, TP_RAPID_N, TP_RAPID_MS);
        return true;
    }
    return false;
}

#endif  // TRIP_BUDDY

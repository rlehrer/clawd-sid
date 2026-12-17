#pragma once
#include "data.h"
#include "ble.h"

enum screen_t {
    SCREEN_SPLASH,
    SCREEN_USAGE,
    // Trip Buddy screens (trip_ui.cpp) — only ever shown in TRIP_BUDDY builds.
    SCREEN_TRIP_HOME,
    SCREEN_TRIP_ITIN,
    SCREEN_TRIP_MSGS,
    SCREEN_TRIP_DRIVER,   // full-screen hotel address for a taxi driver
    SCREEN_TRIP_VOICE,    // recording / sending a voice message
    SCREEN_TRIP_GAME,     // "Clawd Rain" (trip_game.cpp)
    SCREEN_TRIP_SAVER,    // idle screensaver (trip_saver.cpp)
    SCREEN_TRIP_ALARMSET, // alarms set on the board: list + time editor
    SCREEN_TRIP_TEXTS,    // v4: recent texts + the voice-reply confirm card
    SCREEN_TRIP_PRINTER,  // v5: 3D printer progress + camera
    SCREEN_TRIP_FACE,     // Clawd Face: big pixel eyes (also the screensaver, if chosen)
    SCREEN_TRIP_PHRASE,   // Phrasebook: ja / yue / zh phrases with offline audio
    SCREEN_TRIP_WAKE,     // Clawd alarm: one-time wake-up with a countdown and mini Clawds
    SCREEN_TRIP_RECAP,    // v6: Day Trail evening recap (steps, km, route, stops), swipe up/down for days
    SCREEN_TRIP_MAP,      // v7: street map from the relay, Rick as a Clawd, tap = street / city
    // Home edition (home_ui.cpp, -DHOME_EDITION): tides, fishing, Wi-Fi setup.
    SCREEN_HOME_TIDES,
    SCREEN_HOME_FISH,
    SCREEN_HOME_SETUP,
    SCREEN_HOME_SID,      // mini Clawds spell SID, Clawd says "Sid!" (home_sid.cpp)
    SCREEN_TRIP_ALARM,
    SCREEN_COUNT,
};

void ui_init(void);
void ui_update(const UsageData* data);
void ui_tick_anim(void);
void ui_show_screen(screen_t screen);
void ui_toggle_splash(void);
screen_t ui_get_current_screen(void);
void ui_update_ble_status(ble_state_t state, const char* name, const char* mac);
void ui_update_battery(int percent, bool charging);

// Swap the pairing hint's wording when a host keeps failing the handshake
// (ble_pairing_rejected). Without it the board shows "To pair" while the host
// shows the board as paired, and the user is left to reconcile the two.
void ui_set_pairing_rejected(bool rejected);

// ---- Hold-to-pair feedback ----
// The pairing gesture is a blind 3-second hold with a 6-second cut-off, so it
// needs to say where it is while the finger is still down. main.cpp's
// pair_tick() drives this; the overlay floats above whatever screen is up, so
// the gesture also reads on the splash.
enum pair_ui_t {
    PAIR_UI_NONE,       // nothing in progress — hide
    PAIR_UI_HOLDING,    // long-press seen, not armed yet
    PAIR_UI_ARMED,      // inside the window: releasing now pairs
    PAIR_UI_TOO_LONG,   // past the window, heading for power-off
    PAIR_UI_NOT_YET,    // gesture refused: the link hasn't been down long enough
    PAIR_UI_DONE,       // bonds cleared, advertising
};

// The overlay hides itself two seconds after the last call, so a live gesture
// has to keep reporting (pair_tick does it every loop, hold_tick every 100 ms).
// That also ends the states nothing else clears — DONE, and any gesture whose
// finger left without a release event. Repeat calls with an unchanged state are
// cheap: they only feed the timer.
void ui_set_pair_state(pair_ui_t state);

// True while the pairing overlay owns pixels. The splash paints straight to
// the panel on PSRAM-less boards and checks this before its own redraws, the
// same way it consults charge_anim_is_active().
bool ui_pair_overlay_active(void);

// What the touch gestures do on boards with BoardCaps.touch_keys (main.cpp
// supplies the key actions). Ignored elsewhere — there every touch is a tap.
struct UiTouchKeys {
    void (*double_tap)(void);
    void (*hold_start)(void);             // finger held past LVGL's long-press time
    void (*hold_tick)(uint32_t held_ms);  // ~every 100 ms while still held (nullable)
    void (*hold_end)(uint32_t held_ms);   // that finger lifted; held_ms from first contact
};
void ui_set_touch_keys(const UiTouchKeys* keys);

// Keep the usage panels visible for a minute regardless of BLE state, so a
// canned payload from the `demo` serial command can be looked at with no host.
void ui_demo_hold(void);

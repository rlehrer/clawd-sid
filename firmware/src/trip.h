#pragma once
// Trip Buddy — Wi-Fi status relay, itinerary/weather/messages screens and
// offline alarms. Additive to the BLE usage meter: nothing here touches the BLE
// payload or HID path.
//
// Compiled in only when the env sets -DTRIP_BUDDY=1 (today: waveshare_amoled_216_c6).
// Every other board builds exactly as before; shared code calls into this
// module only inside `#if TRIP_BUDDY`.
//
// Data contract: ~/projects/clawd-buddy/CONTRACT.md (v1). See firmware/TRIP_BUDDY.md.

#ifndef TRIP_BUDDY
#define TRIP_BUDDY 0
#endif

#if TRIP_BUDDY
#include <stdint.h>
#include <stddef.h>
#include <time.h>
#include <lvgl.h>
#include "ui.h"

// ---- Lifecycle (main.cpp) ----
void trip_init(void);          // after ui_init(): mounts LittleFS, loads cache, starts the net task
void trip_tick(void);          // every loop
// Serial commands (wifi …, buddy …, info, trip …, alarm test). True if handled.
bool trip_serial_cmd(const char* line);

// ---- Buttons (main.cpp) ----
// A press edge while an alarm rings dismisses it; the caller must then skip
// the button's normal action (HID key etc.). Returns true if consumed.
bool trip_consume_press(void);
// PWR short press on a non-splash screen: cycle Rest → Chat → Itinerary →
// Usage → Game → … True if handled (the caller skips brightness_cycle).
bool trip_handle_pwr(void);
// Screen the periodic "peek" (main.cpp) jumps to from the splash.
screen_t trip_peek_screen(void);

// ---- Screensaver / game hooks (idle.cpp, ui.cpp, main.cpp) ----
void trip_saver_note_activity(void);   // idle_note_activity(): restart the idle timer
bool trip_saver_wake_press(void);      // any press edge; true = it ended the screensaver (eat it)
screen_t trip_resolve_screen(screen_t s);   // SAVER -> the screen it covered (unless starting)
void trip_note_flush(int x1, int y1, int x2, int y2);   // LVGL flushed this area
// BOOT (dir -1) / + key (dir +1) press while an alarm time is being set:
// true = it changed the time (the caller skips the HID key).
bool trip_edit_key(int dir);

// ---- UI glue (ui.cpp) ----
void trip_ui_init(lv_obj_t* scr);      // build the trip containers (hidden)
void trip_ui_hide_all(void);
void trip_ui_show(screen_t s);
bool trip_is_trip_screen(screen_t s);

// ---- Shared with trip_ui.cpp ----
void trip_mark_messages_read(void);    // tap on Chat → POST read_upto
void trip_open_driver(int next_idx);   // hotel (next[] index) or TRIP_IMG_HERE → driver card
void trip_driver_toggle(void);         // tap on the driver card: Hotel <-> Here
void trip_close_overlay(void);         // leave driver/alarm screens
void trip_alarm_dismiss(void);
void trip_brightness_cycle(void);      // long press on trip screens
#endif

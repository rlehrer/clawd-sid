#pragma once
// Trip Buddy internals shared between trip.cpp (logic) and trip_ui.cpp (LVGL).
#include "trip_data.h"
#if TRIP_BUDDY

// ---- trip.cpp ----
time_t trip_now(void);              // UTC epoch from the system clock
bool   trip_clock_ok(void);         // the clock has been set (RTC, SNTP or relay)
int    trip_unread(void);           // msgs.unread, zeroed once read locally
int    trip_next_up_index(void);    // the "Next up" item in g_trip.next, -1 if none
const char* trip_here_posix(void);  // Here's zone (else Home's, else "")
bool   trip_usage_in_cycle(void);
// v4 texts
bool   trip_texts_present(void);
bool   trip_printer_present(void);  // v5: the Printer page joins the cycle    // texts or a draft to show: the Texts page joins the cycle
char   trip_draft_tapped(void);     // 's' / 'c' if Rick already answered the current draft, else 0
void   trip_draft_answer(bool send);   // Send / Cancel tap on the confirm card (queues the ack)   // Usage page is in the PWR/swipe cycle (BLE paired or has data)

// Board alarms (set on the device, NVS). Entries 0..n-1 are in use.
int    trip_lalarm_count(void);
const TripLocalAlarm* trip_lalarm_get(int i);
int    trip_lalarm_save(int i, int hour, int minute, bool daily);   // i = -1: new. Returns index or -1
void   trip_lalarm_delete(int i);
void   trip_lalarm_set_on(int i, bool on);
int64_t trip_lalarm_next_at(int i);  // next ring epoch, 0 = off
int64_t trip_next_alarm_at(void);    // soonest ring-style alarm (board, Clawd or relay), 0 = none

// The Clawd alarm (its own page): one time, Here zone, NVS "wake"; clears
// itself when it rings.
bool     trip_wake_get(int* hour, int* minute);   // false = none set
void     trip_wake_set(int hour, int minute);
void     trip_wake_clear(void);
int64_t  trip_wake_at(void);         // when it rings (also a `wake in N` test), 0 = none / no clock
bool     trip_wake_ringing(void);
uint32_t trip_wake_done_ms(void);    // millis() it was last stopped (0 = never)

// ---- trip_ui.cpp ----
void trip_ui_refresh(void);         // status data changed — redo all text
void trip_ui_tick(void);            // ~1 Hz clock/countdowns + direct-draw upkeep
void trip_ui_set_alarm(const char* label, int64_t at, const char* posix);
// Chirp-style alarm: a banner over whatever is on screen for ~60 s (or a tap).
void trip_ui_banner(const char* head, const char* text);   // head: "Heads-up 9:25 AM"
void trip_ui_banner_hide(void);
bool trip_ui_banner_visible(void);
bool trip_ui_edit_key(int dir);     // + / BOOT while setting an alarm time
bool trip_ui_edit_back(void);
void trip_ui_wake_editor(void);     // the alarm editor in "Clawd alarm" mode (Save / Clear -> the Clawd alarm page)
// Voice reply target on the Texts page: topic "text:<chat>" + the name, or false.
bool trip_ui_text_target(char* topic, size_t tn, char* label, size_t ln);       // PWR on the alarm page: editor -> list (true), list -> false
// Driver card for g_trip.next[idx], or the "Here" side (idx = TRIP_IMG_HERE).
// `bits` (1bpp, may be null) is owned by the UI from here on and freed when
// the card closes. `other` = what a tap switches to (TRIP_IMG_HERE, a next[]
// index, or TRIP_DRV_NONE when a tap closes the card); only the hint uses it.
#define TRIP_DRV_NONE (-2)
void trip_ui_set_driver(int idx, uint8_t* bits, uint16_t w, uint16_t h, int other);
void trip_ui_driver_release(void);
void trip_ui_refresh_voice(void);   // voice/speak state changed (Chat + voice screen)
// The drawn weather glyph (44 x 36, no icon font), for other pages: kind = TWX_* (trip_logic.h), TWX_NONE hides it.
lv_obj_t* trip_ui_wx_glyph(lv_obj_t* parent);
void trip_ui_wx_set(lv_obj_t* glyph, int kind);
#endif

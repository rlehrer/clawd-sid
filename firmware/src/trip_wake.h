// Trip Buddy "Clawd alarm": a one-time wake-up alarm on its own page (after
// the Face in the PWR cycle).
//
//   no alarm      a sleepy Clawd (big loaf, z's) and "Tap to set alarm"
//   counting      "Wake in 6h 12m" big in the middle; mini Clawds nap, sweep,
//                 juggle, fish, read and trip over banana peels above and below
//   last 5 min    the minis go home; the big Clawd stirs, peeks, opens his eyes
//   ringing       Clawd jumps awake and bounces, "Good morning!" is spoken from
//                 the phrase-audio partition, then beeps until a tap anywhere
//
// A tap opens the shared alarm editor (trip_ui.cpp) in "Clawd alarm" mode.
// The alarm itself (NVS, ringing, beeps) is in trip.cpp with the other alarms;
// this file is the page. Pixels go straight to the panel through trip_pix and
// the shared mini-Clawd engine (trip_actors.h); the text is LVGL.
#pragma once
#if TRIP_BUDDY

#include <lvgl.h>

void trip_wake_build(lv_obj_t* page, const lv_font_t* small, const lv_font_t* body, const lv_font_t* title);
void trip_wake_show(void);
void trip_wake_hide(void);
void trip_wake_tick(void);   // every loop while the page is up

#endif  // TRIP_BUDDY

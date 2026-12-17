#pragma once
// Idle screensaver (SCREEN_TRIP_SAVER).
//
// After SAVER_AFTER_MS without a touch or button on Rest / Chat / Itinerary /
// Usage / Game, the screen switches to a dim clock that moves around now and
// then, while a small Clawd wanders through the empty part of the screen
// (walk across, peek in, wave, curl up asleep; rarely with a party hat, a
// sushi-chef hat, or riding a bullet train). At night where Rick is
// (23:00-07:00) or 10 minutes in it goes very dim with no Clawds.
//
// Any press ends it and only ends it (idle_consume_wake_press eats it).
// Alarms, voice and new messages switch screens as usual; "going back" to the
// screensaver goes back to the page it covered (trip_resolve_screen).

#include "trip.h"
#if TRIP_BUDDY
#include "trip_pix.h"

void trip_saver_tick(void);
void trip_saver_shown(bool on);       // trip_ui: the page was shown / hidden
bool trip_saver_deep(void);
uint32_t trip_saver_idle_ms(void);   // since the last touch / button (the alarm page dims by it)

// trip_ui.cpp: the dim clock block.
void    trip_ui_saver_place(int x, int y, bool deep);
PixRect trip_ui_saver_box(void);
#endif

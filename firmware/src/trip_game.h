#pragma once
// "Clawd Rain": a small fixed-shooter on its own page (after Usage).
// Rows of Clawds march side to side and step down, dropping sushi; the
// player's ship follows the finger and fires on its own; three bento boxes
// soak up hits. Drawn straight to the panel through trip_pix (no canvas).

#include "trip.h"
#if TRIP_BUDDY
#include <lvgl.h>

// HUD + message card inside the game's LVGL page. Fonts are the trip UI's.
void trip_game_build(lv_obj_t* page, const lv_font_t* small, const lv_font_t* body, const lv_font_t* title);
void trip_game_show(void);              // page became visible
void trip_game_hide(void);              // page left: a running game pauses
void trip_game_tick(void);              // every loop while the page is shown
bool trip_game_running(void);
void trip_game_pause(void);             // e.g. a heads-up banner arrives (card shown, no drawing)           // a game is in play (not paused / over)
// Touch on the page. `act` is the target's action code (ACT_GAME_MUTE for
// the score), x/y the touch point.
#define TRIP_GAME_ACT_MUTE 300
void trip_game_touch(lv_event_code_t code, int act, int x, int y);
#endif

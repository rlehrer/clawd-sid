// Trip Buddy Phrasebook: the 20 travel essentials in Japanese, Cantonese and
// Mandarin, with recorded audio that plays with no network.
//
// The page (after Itinerary in the PWR cycle) shows the English phrase, the
// romanized pronunciation big in orange, and the native text; a language chip
// (drawn flag + name) cycles ja -> yue -> zh, defaulting to where the
// itinerary says Rick is. Taps on the left / right half (or swipes) move
// between phrases; the Play button speaks the phrase.
//
// The text is compiled in (trip_phrases.h, generated). The audio is a raw
// "phrases" data partition at 0x800000 (trip_phrase_img.h): read straight from
// flash one 256-byte ADPCM block at a time by a short-lived task, decoded and
// sent to the ES8311 through voice_hal_spk_* (the spoken-reply path).
#pragma once
#if TRIP_BUDDY

#include <lvgl.h>
#include <stdint.h>

// Action codes on the page's buttons (lv_obj user_data), routed by trip_ui.cpp.
#define TRIP_PHR_ACT_CHIP 600
#define TRIP_PHR_ACT_PLAY 601

void trip_phrase_build(lv_obj_t* page);   // children of the full-screen page
void trip_phrase_show(void);
void trip_phrase_unbuild(void);           // the page was deleted: forget its objects
void trip_phrase_hide(void);              // stops playback
void trip_phrase_tick(void);              // while the page is up
// Touch: act = user_data of the tapped object, x = where (left / right half).
void trip_phrase_click(int act, int x);
void trip_phrase_step(int dir);           // swipe: +1 next, -1 previous
// Extra clips in the same image, by 4-char tag ("WAKE" = the Clawd alarm's
// "Good morning! Time to get up!"). play_extra stops a phrase that is playing
// first; false when the image has no such clip (an image from before extras:
// the caller falls back to beeps). audio_busy: a clip is playing or queued.
bool trip_phrase_has_extra(const char* tag);
bool trip_phrase_play_extra(const char* tag);
bool trip_phrase_audio_busy(void);
void trip_phrase_audio_stop(void);
// Serial `phrase` (status), `phrase play [n] [ja|yue|zh]`.
bool trip_phrase_serial(const char* line);

#endif  // TRIP_BUDDY

// Trip Buddy "Clawd Face": the orange case is the body, the screen is the face.
// Big pixel eyes drawn straight to the panel through trip_pix (no frame
// buffer), plus one status word that fades in and out at the bottom.
#pragma once
#if TRIP_BUDDY

#include <lvgl.h>
#include <stdint.h>

// LVGL side: the status word label on `page` (black, full screen).
void trip_face_build(lv_obj_t* page, const lv_font_t* word_font);
void trip_face_show(bool saver);     // saver: dimmer, no touch follow, sleepy when deep
void trip_face_hide(void);
void trip_face_tick(void);           // every loop while the face is up (also polls the accel, 25 Hz)
// Touch on the face page: eyes follow while down.
void trip_face_touch(bool down, int x, int y);
// A short click on the face page (after trip_face_touch saw the press and
// release). Pokes an eye / counts toward "grumpy" / holds the look. False =
// not used: a tap away from the eyes with something unread (the caller opens
// Chat or Texts, as before).
bool trip_face_tap(void);
// Serial `face accel|motion|poke|pokes|tap|sim ...` (TRIP_BUDDY.md).
bool trip_face_serial(const char* line);
// Something new to read (Chat message / text): wide eyes + "Ooh, a message!".
void trip_face_poke_message(void);
// Show `text` as the status word for `ms` (settings feedback).
void trip_face_say(const char* text, uint32_t ms);

// The screensaver can use the face instead of the wandering Clawds (NVS "face_sv").
bool trip_face_saver_mode(void);
void trip_face_set_saver_mode(bool on);
void trip_face_load_settings(void);

#endif  // TRIP_BUDDY

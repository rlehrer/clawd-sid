#pragma once
#include <stdbool.h>
#include <stdint.h>

// Optional voice audio: 16 kHz mono capture from the board's microphones and
// mono playback on its speaker. Trip Buddy (v2) uses it to record messages
// and play spoken replies. Boards without it get the weak defaults in
// voice_hal_defaults.cpp (available() == false, begin() fails).
//
// begin/read/write/end may be called from any one task at a time (Trip
// Buddy's recorder or net task), not the LVGL loop. They share the audio bus
// with the chime: while a voice stream is open, chimes are skipped.

bool voice_hal_available(void);

// Microphones. begin() claims the audio bus at `rate` and powers the mics.
// read() blocks until `max_samples` mono samples arrive (or timeout) and
// returns how many it got.
bool voice_hal_mic_begin(uint32_t rate);
int  voice_hal_mic_read(int16_t* mono, int max_samples, uint32_t timeout_ms);
void voice_hal_mic_end(void);
// Which input the board settled on for the last recording ("avg", "L", "R")
// and the per-channel peak levels it saw. For bring-up diagnostics.
const char* voice_hal_mic_mode(int* peak_l, int* peak_r);

// Speaker. write() blocks while the DMA drains (paces the caller).
bool voice_hal_spk_begin(uint32_t rate);
bool voice_hal_spk_write(const int16_t* mono, int n);
void voice_hal_spk_end(void);

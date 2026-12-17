#pragma once
// Trip Buddy status document: the parsed struct (trip_types.h) and the file
// side of parsing. The JSON is parsed once per change into g_trip; the UI and
// the alarm logic read only the struct, never the JSON.

#include "trip.h"
#if TRIP_BUDDY
#include <stdint.h>
#include <stddef.h>
#include <time.h>
#include "trip_types.h"

// Parse a status document from a LittleFS file into *out (out is fully
// rewritten on success, untouched on failure). Bounded: see trip_types.h.
// addr_img payloads are filtered out here (see trip_load_addr_img). `err`
// gets a short reason on failure.
bool trip_parse_file(const char* path, TripStatus* out, char* err, size_t err_sz);

// Decode an addr_img from the status file into a malloc'd 1bpp buffer
// ((w+7)/8 bytes per row). idx >= 0: next[idx].addr_img; TRIP_IMG_HERE:
// here_addr.addr_img. Caller frees. Null on failure / no image.
#define TRIP_IMG_HERE (-1)
uint8_t* trip_load_addr_img(const char* path, int idx, uint16_t* w, uint16_t* h);

// Format `t` in the given POSIX TZ ("JST-9", "PST8PDT,M3.2.0,M11.1.0"); falls
// back to UTC when posix is empty. Uses setenv("TZ")/tzset per call.
void trip_localtime(time_t t, const char* posix, struct tm* out);
// "10:25 PM" (12-hour, Rick's preference) into buf.
void trip_fmt_time12(const struct tm* tm, char* buf, size_t n);

// The single parsed status the whole module works from (trip.cpp owns it).
extern TripStatus g_trip;
#endif

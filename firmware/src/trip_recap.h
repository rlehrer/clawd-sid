#pragma once
// Trip Buddy Recap page (contract v6, trip_recap.cpp) and Map page (contract
// v7, trip_map.cpp). Both are swipe pages after the Itinerary:
// Itinerary -> Map -> (Recap) -> Phrasebook. Their data is fetched by the net
// task (trip_net.cpp) only while the page is up (plus the recap once in the
// evening), into LittleFS files that also serve offline.

#include "trip.h"
#if TRIP_BUDDY
#include <lvgl.h>

// ---- Recap (Day Trail evening recap) ----
void trip_recap_init(void);           // trip_init, after LittleFS is mounted: load the cached recap
bool trip_recap_present(void);        // a recap is cached: the page joins the cycle
void trip_recap_build(lv_obj_t* page, const lv_font_t* small, const lv_font_t* body, const lv_font_t* title);
void trip_recap_show(void);
void trip_recap_hide(void);
void trip_recap_unbuild(void);          // the page was deleted: forget its objects
void trip_recap_tick(void);           // every loop: fetch results, the evening fetch, the page's minute upkeep
void trip_recap_day(int dir);         // up/down swipe: +1 a later day, -1 an earlier one
void trip_recap_click(int act);
bool trip_recap_serial(const char* line);
#define TRIP_RECAP_ACT_STOPS 600      // the stops list: next three stops

// ---- Map ----
void trip_map_build(lv_obj_t* page, const lv_font_t* small, const lv_font_t* body, const lv_font_t* title);
void trip_map_show(void);
void trip_map_hide(void);
void trip_map_tick(void);             // while the page is up
void trip_map_toggle_zoom(void);      // tap: street <-> city
bool trip_map_serial(const char* line);
#endif

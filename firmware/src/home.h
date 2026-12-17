#pragma once
// Home edition ("Sid edition") of Trip Buddy: -DHOME_EDITION=1 together with
// -DTRIP_BUDDY=1 (env waveshare_amoled_216_c6_home). The trip relay, itinerary,
// chat, texts, printer, map, recap, voice and phrasebook sources are not built
// at all (build_src_filter); these home*.cpp files implement the trip.h hooks
// that main.cpp / ui.cpp / idle.cpp call, and keep the shared fun pages (Clawd
// Face, Clawd alarm, game, screensaver). See firmware/HOME_EDITION.md.
//
//   home.cpp        clock, Clawd alarm, buttons, page cycle, serial commands
//   home_net.cpp    Wi-Fi (up to 3 saved networks), SNTP, Open-Meteo + NOAA fetches, caches
//   home_portal.cpp SoftAP "Clawd-Setup" + captive portal (DNS + web form)
//   home_ui.cpp     the pages (Home, Tides, Fishing, Setup, alarm editor, saver clock),
//                   the "Rick says hi" note overlay
//   home_sid.cpp    the "Sid" page (mini Clawds spell SID, Clawd says "Sid!")
//   home_logic.h    pure math / parsing (host-tested)

#include "trip.h"
#ifndef HOME_EDITION
#define HOME_EDITION 0
#endif
#if TRIP_BUDDY && HOME_EDITION
#include <stdint.h>
#include <stddef.h>
#include "home_logic.h"
#include <lvgl.h>

#define HOME_NETS 3          // 0 = Home, 1 = iPhone hotspot, 2 = Other
#define HOME_AP_SSID "Clawd-Setup"

struct HomeNet { char ssid[33]; char pass[64]; };

struct HomeCfg {
    HomeNet nets[HOME_NETS];
    char   city[32];
    double lat, lon;
    char   tz[48];               // POSIX TZ
    char   spot[32];
    double slat, slon;
    char   station[8];           // NOAA tide-prediction station
    char   met[8];               // NOAA station for water temperature ("" = none)
};

struct HomeWx {                  // Open-Meteo forecast "current" + today's daily
    bool    has;
    int64_t at;                  // when it was fetched
    float   temp_f;
    int     code;                // WMO
    float   wind_mph, wind_dir, gust_mph;
    bool    is_day;
    bool    has_hilo;
    float   hi_f, lo_f;
};

struct HomeMarine {
    bool    has;
    int64_t at;
    float   wave_ft, wave_s, wave_dir;
    float   swell_ft, swell_s;
    bool    has_sst;
    float   sst_f;
};

struct HomeWater { bool has; int64_t at; float f; };

struct HomeNote { char id[40]; char from[24]; char text[404]; };   // "Rick says hi" (text <= 200 chars)

// ---- home.cpp ----
time_t      trip_now(void);
bool        trip_clock_ok(void);
const char* trip_here_posix(void);
const HomeCfg& home_cfg(void);
void        home_cfg_save(const HomeCfg& c);         // whole config (portal) -> NVS, wakes the net task
bool        home_has_networks(void);
void        home_go_page(int dir);                    // swipe / PWR order

// ---- home_net.cpp ----
void        home_net_begin(void);
void        home_net_kick(void);                      // retry Wi-Fi / fetch now
bool        home_net_connected(void);
const char* home_net_ssid(void);
bool        home_net_take_time_synced(void);
bool        home_net_take_update(void);               // data changed since the last call (UI refresh)
void        home_net_get(HomeWx* city, HomeWx* spot, HomeMarine* m, HomeWater* w);
void        home_net_tides(HlTides* out);             // a copy of the cached tides
void        home_net_print(void);                     // `info` lines
void        home_net_fetch_all(void);                 // `fetch`: everything now
void        home_net_cfg_changed(void);               // new networks / place: reconnect, refetch
// The portal owns the radio while it runs: the net task lets go of Wi-Fi.
void        home_net_pause(bool on);
bool        home_net_paused(void);                    // the net task has let go
// "Rick says hi" notes (relay /sid/note, read-only token; both only in NVS).
bool        home_net_note_cfg(const char* url, const char* tok);   // false: bad input
void        home_net_note_cfg_clear(void);
bool        home_net_note_configured(void);
bool        home_net_take_note(HomeNote* out);        // a new (or still unread) note: show it
void        home_net_note_seen(const char* id);       // Sid tapped it away
const char* home_net_note_seen_id(void);
int         home_net_note_last_code(void);

// ---- home_portal.cpp ----
void        home_portal_start(void);
void        home_portal_stop(void);
bool        home_portal_active(void);
void        home_portal_tick(void);
int         home_portal_clients(void);                // phones joined to the AP
bool        home_portal_saved(char* ssid, size_t n);  // just saved: which network (one-shot)

// ---- home_ui.cpp ----
void        home_ui_refresh(void);                    // data changed
void        home_ui_tick(void);
void        home_ui_setup_state(void);                // the portal changed state
bool        home_ui_edit_key(int dir);
bool        home_ui_edit_back(void);
void        home_ui_note_show(const HomeNote& n);     // takes over the screen until a tap
bool        home_ui_note_up(void);
void        home_ui_note_dismiss(void);

// ---- home_sid.cpp ----
void        home_sid_build(lv_obj_t* page);
void        home_sid_show(void);
void        home_sid_hide(void);
void        home_sid_tick(void);
void        home_sid_tap(void);
#endif

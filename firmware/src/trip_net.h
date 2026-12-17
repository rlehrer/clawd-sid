#pragma once
// Trip Buddy networking: saved Wi-Fi networks, relay URL/token (all in NVS),
// a background FreeRTOS task that keeps Wi-Fi up with backoff, polls
// GET {BASE}/buddy every 60 s over HTTPS (ETag / 304), and posts acks.
//
// Threading: the net task touches only Wi-Fi, HTTPS, NVS and its own LittleFS
// download file (/dl.json). It never touches LVGL or I2C. Results are handed to
// the main loop through trip_net_take_download().

#include "trip.h"
#if TRIP_BUDDY
#include <stdint.h>
#include <stddef.h>

#define TRIP_MAX_NETS      4
#define TRIP_DL_PATH       "/dl.json"
#define TRIP_STATUS_PATH   "/status.json"
#define TRIP_POLL_MS       60000UL

void trip_net_begin(void);

// Serial-command helpers (main task).
bool trip_net_wifi_add(const char* ssid, const char* pass);   // replaces same SSID
bool trip_net_wifi_remove(const char* ssid);
void trip_net_wifi_clear(void);
void trip_net_wifi_list(void);                                // prints to Serial
bool trip_net_set_url(const char* base);
bool trip_net_set_token(const char* token);
void trip_net_print_config(void);
void trip_net_poll_now(void);

// Main loop: a fresh 200 download is waiting in TRIP_DL_PATH. The main task
// parses it, then calls trip_net_download_done(ok) — on ok the pending ETag is
// committed (so the next poll can get a 304); on failure it is dropped.
bool trip_net_take_download(void);
void trip_net_download_done(bool ok);
// Forget the ETag (e.g. the cached status file is missing/corrupt).
void trip_net_clear_etag(void);

// Queue acks for the relay (merged server-side; see relay mergeAck).
void trip_net_ack_read(int64_t read_upto);
void trip_net_ack_alarm(const char* id);
void trip_net_ack_text(bool send, const char* draft_id);
// v5 printer camera (160x120 RGB565 LE, TRIP_CAM_BYTES) into TRIP_CAM_PATH.
#define TRIP_CAM_PATH  "/cam.raw"
#define TRIP_CAM_DL    "/cam.dl"
#define TRIP_CAM_W     160
#define TRIP_CAM_H     120
#define TRIP_CAM_BYTES (TRIP_CAM_W * TRIP_CAM_H * 2)
void trip_net_cam_request(void);       // fetch once (If-None-Match), when the net task is free
void trip_net_cam_cancel(void);        // page left: don't start one
bool trip_net_take_cam(void);          // a frame is in TRIP_CAM_PATH (new, or unchanged 304)
void trip_net_cam_reading(bool on);    // the UI has the file open: the net task waits to replace it   // v4: {"text_send"|"text_cancel": id}

// v6 Day Trail recap: GET /buddy/recap[?day=YYYY-MM-DD] streamed into
// TRIP_RECAP_DL; the main task parses it and keeps it as TRIP_RECAP_PATH
// (only the day on screen is cached). Requested by the main task only.
#define TRIP_RECAP_PATH "/recap.json"
#define TRIP_RECAP_DL   "/recap.dl"
#define TRIP_RECAP_DL_MAX 8192          // the contract says < 4 KB; bigger bodies are refused
void trip_net_recap_request(const char* day, const char* etag);   // day "" = newest; etag of the cached copy or ""
// A finished request: *code = 200 (body in TRIP_RECAP_DL, *etag set), 304,
// 404, or <= 0 / other = failed. `day` = what was asked ("" = newest).
bool trip_net_take_recap(int* code, char* day, size_t dn, char* etag, size_t en);
bool trip_net_recap_pending(void);

// v7 map: GET /buddy/map?z=street|city, 240x212 RGB565 LE (TRIP_MAP_BYTES),
// streamed to LittleFS like the camera frame. /map.meta remembers what the
// file shows, so a reboot keeps the last map for offline use.
#define TRIP_MAP_PATH "/map.raw"
#define TRIP_MAP_DL   "/map.dl"
#define TRIP_MAP_META "/map.meta"
#define TRIP_MAP_W     240
#define TRIP_MAP_H     212
#define TRIP_MAP_BYTES (TRIP_MAP_W * TRIP_MAP_H * 2)   // 101,760
struct TripMapMeta {
    uint32_t magic;          // TRIP_MAP_MAGIC when valid
    uint8_t  city;           // 0 street, 1 city
    int64_t  pos_at;         // X-Map-At: when Rick was at the spot shown
    int64_t  got_at;         // epoch the board stored it (0 = clock unknown)
    char     src[8];         // X-Map-Src: trail | here
    char     etag[72];
};
#define TRIP_MAP_MAGIC 0x4D415031u
void trip_net_map_request(bool city);    // fetch once (If-None-Match when the file is that zoom)
void trip_net_map_cancel(void);          // page left: don't start one
bool trip_net_take_map(int* code);       // finished: 200/304 = file good, 404 = deleted, else failed
void trip_net_map_reading(bool on);      // the UI has the file open: the net task waits to replace it
bool trip_net_map_meta(TripMapMeta* out);   // false = no map on flash
void trip_net_map_forget(void);          // delete the saved map (serial `map clear`)

// Status for the UI / `info`.
bool        trip_net_connected(void);
const char* trip_net_ssid(void);           // current SSID or ""
uint32_t    trip_net_last_ok_ms(void);     // millis() of the last 200/304, 0 = never
int         trip_net_last_http(void);      // last HTTP status (or negative error)
bool        trip_net_configured(void);     // url + token + at least one network
// SNTP has set the clock since the last call (main writes it to the RTC).
bool        trip_net_take_time_synced(void);
#endif

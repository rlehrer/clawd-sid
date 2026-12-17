#pragma once
// Trip Buddy status document (CONTRACT.md v1 + v2 voice + v3 rest/chat/here)
// as a fixed-size struct. No Arduino / LVGL dependencies, so the host parse
// test (test/test_trip_parse) can use it too. Strings are already sanitized
// for the device fonts (trip_sanitize). Sizes are generous for the contract's
// examples and truncate (never overflow) beyond that.

#include <stdint.h>
#include <stddef.h>

#define TRIP_MAX_NEXT    6     // contract: "max 6"
#define TRIP_MAX_ALARMS  8
#define TRIP_MAX_NEEDS   4
#define TRIP_POSIX_LEN   48

struct TripPlace {
    char city[32];
    char posix[TRIP_POSIX_LEN];
};

struct TripWx {
    char  d[16];               // "Today", "Tue"
    bool  has_now;
    float now_c, hi_c, lo_c;
    bool  has_hi, has_lo;
    char  ic[8];
    int   rain;                // %, -1 = absent
};

// v3 `wx_now.here` / `wx_now.home`: current conditions.
struct TripWxNow {
    bool  has;                 // object present with a temperature
    float t_c, hi_c, lo_c;
    bool  has_hi, has_lo;
    int   code;                // WMO, -1 = absent
};

struct TripItem {
    char    kind[8];           // flight | hotel | event (unknown kinds kept verbatim)
    char    title[80];
    int64_t at;                // UTC epoch, 0 = absent
    char    posix[TRIP_POSIX_LEN];
    char    sub[56];
    char    addr_en[120];
    bool    has_img;           // addr_img present (decoded lazily, trip_load_addr_img)
    uint16_t img_w, img_h;
};

enum { TRIP_ALARM_RING = 0, TRIP_ALARM_CHIRP = 1 };   // contract: alarms[].style

struct TripAlarm {
    char    id[48];
    int64_t at;
    char    label[80];
    uint8_t style;             // TRIP_ALARM_RING (default) or TRIP_ALARM_CHIRP
};

// Alarms set on the board itself (NVS, never sent to the relay). A wall-clock
// time in the Here zone; `last` = the occurrence already rung (or the moment
// it was saved/switched on), so each occurrence rings once.
#define TRIP_LOCAL_ALARMS 6
struct TripLocalAlarm {
    uint8_t used, on, daily, hour, minute, pad[3];
    int64_t last;
};

struct TripNeed {
    char topic[28];
    char text[100];
};

#define TRIP_MAX_TOPICS  4     // contract v2: "<= 4 recent"

struct TripTopic {
    char id[24];               // Telegram thread id, echoed back verbatim as `topic`
    char label[28];
};

// v3 `thread`: the current voice topic's back-and-forth, newest last.
#define TRIP_THREAD_MAX   12   // contract: "<= 12 entries"
#define TRIP_CHAT_TEXT    284  // contract: "<= 280 chars" (+ room for ASCII folding)

struct TripChatItem {
    bool    me;                // from == "me" (Rick), else Claude
    bool    voice;
    int64_t at;
    char    text[TRIP_CHAT_TEXT];
};

struct TripThread {
    bool     has;
    char     topic[24];
    char     label[28];
    uint8_t  n;
    uint32_t sig;              // fingerprint of the item ids (trip_fnv1a)
    TripChatItem items[TRIP_THREAD_MAX];
};

// v3 `here_addr`: where Rick is now, for the driver card's "Here" side.
struct TripHereAddr {
    bool     has;
    char     label[48];
    char     addr_en[120];
    int64_t  at;
    bool     has_img;
    uint16_t img_w, img_h;
};

// v4: recent incoming texts (iMessage/SMS) and a voice-reply draft. Bodies
// stay in RAM/the status cache only: never printed to the serial log.
#define TRIP_TEXTS_MAX 6
struct TripText {
    char    id[24];
    char    from[40];
    char    group[40];             // group chats only
    char    chat[16];              // "c<digits>": the reply address (topic=text:<chat>)
    int64_t at;
    char    text[204];
};

enum TripDraftState {
    TDS_NONE = 0, TDS_PENDING, TDS_SENDING, TDS_SENT, TDS_FAILED, TDS_CANCELLED, TDS_EXPIRED,
};
struct TripDraft {
    bool    has;
    uint8_t state;                 // TripDraftState
    char    id[44];                // [A-Za-z0-9-]{1,40}
    char    chat[16];
    char    to[40];
    char    text[284];
};

// v5: Rick's 3D printer (Bambu via the Mac). The camera frame is fetched
// separately (GET /buddy/cam, 160x120 RGB565 LE) only while the page is up.
enum TripPrinterState {
    TPS_UNKNOWN = 0, TPS_PRINTING, TPS_PAUSED, TPS_IDLE, TPS_FINISHED, TPS_FAILED, TPS_OFFLINE,
};
enum TripPrinterAlert { TPA_NONE = 0, TPA_DONE, TPA_FAILED, TPA_ATTENTION };
#define TRIP_AMS_MAX 4
struct TripAms {
    uint32_t rgb;                  // 0xRRGGBB
    char     type[12];
    bool     active;
};
struct TripPrinter {
    bool     has;
    uint8_t  state;                // TripPrinterState
    char     name[28];
    char     job[44];
    int16_t  pct;                  // -1 unknown
    int32_t  left_min;             // -1 unknown
    int64_t  eta;                  // 0 unknown
    int16_t  layer, layers;        // 0 unknown
    bool     has_nozzle, has_bed;
    int16_t  nozzle, bed;          // °C
    TripAms  ams[TRIP_AMS_MAX];
    uint8_t  ams_n;
    uint8_t  alert_kind;           // TripPrinterAlert, TPA_NONE = no alert
    char     alert_id[44];
    char     alert_text[84];
    int64_t  cam_at;               // 0 = no camera frame
};

struct TripStatus {
    bool    valid;
    int64_t gen;
    TripPlace here, home;
    bool    has_here, has_home;
    TripWx  wx[2];
    uint8_t wx_n;
    bool    units_f;
    TripItem next[TRIP_MAX_NEXT];
    uint8_t next_n;
    TripAlarm alarms[TRIP_MAX_ALARMS];
    uint8_t alarm_n;
    int     unread;
    bool    has_last;
    char    last_topic[28];
    char    last_text[220];
    int64_t last_at;
    TripNeed needs[TRIP_MAX_NEEDS];
    uint8_t needs_n;
    bool    has_usage;
    int     usage_s, usage_w;
    // v2 voice
    bool      has_voice;
    TripTopic voice_def;                       // default target (voice.topic/label)
    TripTopic topics[TRIP_MAX_TOPICS];
    uint8_t   topic_n;
    bool      has_vlast;
    char      vlast_id[40];
    char      vlast_state[16];                 // sent | transcribing | failed
    char      vlast_text[160];
    bool      has_speak;
    char      speak_id[48];
    char      speak_topic[24];
    char      speak_url[240];                  // kept verbatim (ASCII), resolved at play time
    int32_t   speak_bytes;
    char      speak_text[124];
    // v3
    TripWxNow    now_here, now_home;
    bool         has_dest;                     // `dest`: next trip city, sent while Rick is home
    TripPlace    dest;
    TripWxNow    dest_wx;
    TripThread   thread;
    TripHereAddr here_addr;
    // v4
    bool      has_texts;
    int       texts_unread;
    uint8_t   text_n;
    TripText  texts[TRIP_TEXTS_MAX];           // newest first
    TripDraft draft;
    // v5
    TripPrinter printer;
};

// Status file limits. Files over TRIP_STATUS_MAX_BYTES are rejected, and the
// JSON document may not use more than TRIP_JSON_HEAP_LIMIT bytes of heap.
#define TRIP_STATUS_MAX_BYTES  (32 * 1024)
#define TRIP_JSON_HEAP_LIMIT   (28 * 1024)   // v4 texts + draft: host peak 23.1 KB at the contract maximum (64-bit; less on the C6)
#define TRIP_IMG_MAX_BYTES     (16 * 1024)

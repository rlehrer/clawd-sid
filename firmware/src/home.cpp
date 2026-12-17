// Home edition glue: config (NVS "home"), clock, the Clawd alarm (beeps only),
// buttons, the page cycle and the serial commands. Implements the trip.h
// hooks main.cpp / ui.cpp / idle.cpp call in TRIP_BUDDY builds.

#include "home.h"
#if TRIP_BUDDY && HOME_EDITION

#include <Arduino.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <WiFi.h>
#include <sys/time.h>
#include <esp_heap_caps.h>
#include "trip_internal.h"
#include "trip_logic.h"
#include "trip_face.h"
#include "trip_game.h"
#include "trip_mem.h"
#include "ui.h"
#include "idle.h"
#include "brightness.h"
#include "chime.h"
#include "ble.h"
#include "hal/rtc_hal.h"
#include "hal/sound_hal.h"

static bool fs_ok = false;

// ---------------------------------------------------------------------------
// Config
// ---------------------------------------------------------------------------

// Defaults: San Francisco for the clock and weather; Pacifica Pier for
// fishing, with NOAA 9414131 Pillar Point Harbor (the nearest open-coast
// harmonic tide-prediction station; checked against the NOAA metadata API)
// and 9415020 Point Reyes (open coast) for the measured water temperature
// (9414290 San Francisco had no water-temperature data on 2026-12-16).
static HomeCfg cfg;

static void cfg_defaults(HomeCfg& c) {
    memset(&c, 0, sizeof(c));
    strlcpy(c.city, "San Francisco", sizeof(c.city));
    c.lat = 37.7749; c.lon = -122.4194;
    strlcpy(c.tz, "PST8PDT,M3.2.0,M11.1.0", sizeof(c.tz));
    strlcpy(c.spot, "Pacifica Pier", sizeof(c.spot));
    c.slat = 37.6330; c.slon = -122.4950;
    strlcpy(c.station, "9414131", sizeof(c.station));
    strlcpy(c.met, "9415020", sizeof(c.met));
}

static void cfg_load(void) {
    cfg_defaults(cfg);
    Preferences p;
    p.begin("home", true);
    HomeCfg c;
    if (p.getBytesLength("cfg") == sizeof(c) && p.getBytes("cfg", &c, sizeof(c)) == sizeof(c)) {
        for (int i = 0; i < HOME_NETS; i++) { c.nets[i].ssid[32] = '\0'; c.nets[i].pass[63] = '\0'; }
        c.city[31] = c.spot[31] = c.tz[47] = c.station[7] = c.met[7] = '\0';
        cfg = c;
    }
    p.end();
}

const HomeCfg& home_cfg(void) { return cfg; }

void home_cfg_save(const HomeCfg& c) {
    cfg = c;
    Preferences p;
    p.begin("home", false);
    p.putBytes("cfg", &cfg, sizeof(cfg));
    p.end();
    home_net_cfg_changed();
    home_ui_refresh();
}

bool home_has_networks(void) {
    for (int i = 0; i < HOME_NETS; i++) if (cfg.nets[i].ssid[0]) return true;
    return false;
}

const char* trip_here_posix(void) { return cfg.tz; }

// ---------------------------------------------------------------------------
// Clock
// ---------------------------------------------------------------------------
enum { TSRC_NONE, TSRC_RTC, TSRC_SNTP, TSRC_MANUAL };
static int time_src = TSRC_NONE;

time_t trip_now(void) { return time(nullptr); }
bool trip_clock_ok(void) { return trip_time_valid((int64_t)time(nullptr)); }

static void set_clock(time_t t, int src) {
    struct timeval tv = {t, 0};
    settimeofday(&tv, nullptr);
    time_src = src;
}

void trip_localtime(time_t t, const char* posix, struct tm* out) {
    setenv("TZ", (posix && *posix) ? posix : "UTC0", 1);
    tzset();
    localtime_r(&t, out);
}

void trip_fmt_time12(const struct tm* tm, char* buf, size_t n) {
    int h = tm->tm_hour % 12;
    if (h == 0) h = 12;
    snprintf(buf, n, "%d:%02d %s", h, tm->tm_min, tm->tm_hour < 12 ? "AM" : "PM");
}

// ---------------------------------------------------------------------------
// The Clawd alarm: one time, NVS "home"/"wake", beeps until a tap. (No voice
// clip: this board has no phrase-audio image.)
// ---------------------------------------------------------------------------
static TripLocalAlarm wake;
static int64_t  wake_test_at = 0;
static bool     ringing = false;
static uint32_t ring_start_ms = 0, ring_chime_ms = 0, ring_wake_ms = 0, wake_done_ms = 0;
#define WAKE_BEEP_EVERY_MS 1500
#define WAKE_SOUND_FOR_MS  (5UL * 60UL * 1000UL)

static int64_t now_or_zero(void) { return trip_clock_ok() ? (int64_t)trip_now() : 0; }

static void wake_load(void) {
    memset(&wake, 0, sizeof(wake));
    Preferences p;
    p.begin("home", true);
    if (p.getBytesLength("wake") == sizeof(wake)) p.getBytes("wake", &wake, sizeof(wake));
    p.end();
    if (!wake.used || wake.hour >= 24 || wake.minute >= 60) memset(&wake, 0, sizeof(wake));
}

static void wake_save(void) {
    Preferences p;
    p.begin("home", false);
    p.putBytes("wake", &wake, sizeof(wake));
    p.end();
}

bool trip_wake_get(int* hour, int* minute) {
    if (!wake.used) return false;
    if (hour) *hour = wake.hour;
    if (minute) *minute = wake.minute;
    return true;
}

void trip_wake_set(int hour, int minute) {
    memset(&wake, 0, sizeof(wake));
    wake.used = 1;
    wake.on = 1;
    wake.hour = (uint8_t)(hour % 24);
    wake.minute = (uint8_t)(minute % 60);
    wake.last = now_or_zero();
    wake_save();
    Serial.printf("wake: set %02d:%02d (rings %lld)\n", wake.hour, wake.minute, (long long)trip_wake_at());
}

void trip_wake_clear(void) {
    if (!wake.used && !wake_test_at) return;
    memset(&wake, 0, sizeof(wake));
    wake_test_at = 0;
    wake_save();
    Serial.println("wake: cleared");
}

int64_t trip_wake_at(void) {
    if (wake_test_at) return wake_test_at;
    if (!wake.used || !trip_clock_ok()) return 0;
    const int64_t from = wake.last ? wake.last : (int64_t)trip_now();
    return trip_once_alarm_at(from, wake.hour, wake.minute, trip_here_posix());
}

bool     trip_wake_ringing(void) { return ringing; }
uint32_t trip_wake_done_ms(void) { return wake_done_ms; }
int64_t  trip_next_alarm_at(void) {
    const int64_t a = trip_wake_at();
    return (a && trip_clock_ok() && a >= (int64_t)trip_now()) ? a : 0;
}

static void start_ring(void) {
    ringing = true;
    ring_start_ms = millis();
    ring_chime_ms = millis() - WAKE_BEEP_EVERY_MS + 600;   // first beeps right after the page is up
    ring_wake_ms = 0;
    Serial.println("ALARM clawd");
    idle_note_activity();
    ui_show_screen(SCREEN_TRIP_WAKE);
}

void trip_alarm_dismiss(void) {
    if (!ringing) return;
    ringing = false;
    Serial.println("ALARM_DONE clawd");
    wake_done_ms = millis();
    if (!wake_done_ms) wake_done_ms = 1;
    ui_show_screen(SCREEN_TRIP_WAKE);                   // "Good morning!" stays a minute
}

static void alarm_tick(void) {
    const uint32_t ms = millis();
    if (ringing) {
        if (ms - ring_start_ms < WAKE_SOUND_FOR_MS && ms - ring_chime_ms >= WAKE_BEEP_EVERY_MS) {
            ring_chime_ms = ms;
            chime_play_cue(CHIME_CUE_WAKE_BEEP);
        }
        if (ms - ring_wake_ms >= 10000) { ring_wake_ms = ms; idle_note_activity(); }
        if (ui_get_current_screen() != SCREEN_TRIP_WAKE) ui_show_screen(SCREEN_TRIP_WAKE);
        return;
    }
    if (!trip_clock_ok()) return;
    const int64_t now = (int64_t)trip_now();
    if (wake_test_at && now >= wake_test_at) { wake_test_at = 0; start_ring(); return; }
    if (!wake.used) return;
    if (!wake.last) { wake.last = now; wake_save(); }
    int64_t occ = 0;
    const int r = trip_once_alarm_check(now, wake.hour, wake.minute, wake.last, trip_here_posix(), &occ);
    if (!r) return;
    memset(&wake, 0, sizeof(wake));                     // one time: cleared as it fires (or once missed)
    wake_save();
    if (r < 0) { Serial.printf("wake: missed (due %lld) - cleared\n", (long long)occ); return; }
    start_ring();
}

// ---------------------------------------------------------------------------
// Pages and buttons
// ---------------------------------------------------------------------------

// Home -> Tides -> Fishing -> Face -> Clawd alarm -> Game -> Home (PWR and swipes).
static const screen_t ORDER[] = {SCREEN_TRIP_HOME, SCREEN_HOME_SID, SCREEN_HOME_TIDES, SCREEN_HOME_FISH,
                                 SCREEN_TRIP_FACE, SCREEN_TRIP_WAKE, SCREEN_TRIP_GAME};
#define ORDER_N ((int)(sizeof(ORDER) / sizeof(ORDER[0])))

void home_go_page(int dir) {
    const screen_t cur = ui_get_current_screen();
    int i = 0;
    for (int k = 0; k < ORDER_N; k++) if (ORDER[k] == cur) i = k;
    ui_show_screen(ORDER[(i + dir + ORDER_N) % ORDER_N]);
}

bool trip_consume_press(void) {
    if (!ringing) return false;
    idle_note_activity();
    trip_alarm_dismiss();
    return true;
}

bool trip_handle_pwr(void) {
    if (home_ui_note_up()) { home_ui_note_dismiss(); return true; }   // PWR also closes a note
    const screen_t cur = ui_get_current_screen();
    switch (cur) {
    case SCREEN_TRIP_ALARMSET:
        if (!home_ui_edit_back()) ui_show_screen(SCREEN_TRIP_WAKE);
        return true;
    case SCREEN_HOME_SETUP:
        if (home_portal_active()) home_portal_stop();
        ui_show_screen(SCREEN_TRIP_HOME);
        return true;
    case SCREEN_SPLASH:
        ui_toggle_splash();
        return true;
    default:
        for (int k = 0; k < ORDER_N; k++) if (ORDER[k] == cur) { home_go_page(+1); return true; }
        ui_show_screen(SCREEN_TRIP_HOME);
        return true;
    }
}

bool trip_edit_key(int dir) { return home_ui_edit_key(dir); }
screen_t trip_peek_screen(void) { return SCREEN_TRIP_HOME; }
void trip_brightness_cycle(void) { brightness_cycle(); }
void trip_close_overlay(void) { if (ringing) trip_alarm_dismiss(); }

// No voice / HID gesture on +/KEY in this edition: plain Shift+Tab (BLE is
// never started, so it goes nowhere).
bool trip_voice_key_down(void) { return false; }
void trip_voice_key_held(void) {}
bool trip_voice_key_up(void) { return false; }

// ---------------------------------------------------------------------------
// Serial
// ---------------------------------------------------------------------------

static void print_info(void) {
    multi_heap_info_t hi;
    heap_caps_get_info(&hi, MALLOC_CAP_INTERNAL);
    Serial.printf("INFO heap free=%u min_ever=%u largest=%u\n", (unsigned)hi.total_free_bytes,
                  (unsigned)hi.minimum_free_bytes, (unsigned)hi.largest_free_block);
    const char* src = time_src == TSRC_RTC ? "rtc" : time_src == TSRC_SNTP ? "sntp" : time_src == TSRC_MANUAL ? "manual" : "none";
    Serial.printf("INFO time %lld (%s) src=%s tz=%s\n", (long long)trip_now(), trip_clock_ok() ? "valid" : "NOT SET", src,
                  cfg.tz);
    int n = 0;
    for (int i = 0; i < HOME_NETS; i++) if (cfg.nets[i].ssid[0]) n++;
    Serial.printf("INFO networks saved=%d portal=%d clients=%d | city=\"%s\" %.4f,%.4f | spot=\"%s\" %.4f,%.4f station=%s met=%s\n",
                  n, home_portal_active(), home_portal_clients(), cfg.city, cfg.lat, cfg.lon, cfg.spot, cfg.slat,
                  cfg.slon, cfg.station, cfg.met);
    if (fs_ok) Serial.printf("INFO fs used=%u/%u\n", (unsigned)LittleFS.usedBytes(), (unsigned)LittleFS.totalBytes());
    home_net_print();
}

static void print_sky(void) {
    if (!trip_clock_ok()) { Serial.println("SKY_ERR clock not set"); return; }
    const time_t now = trip_now();
    struct tm tm;
    trip_localtime(now, cfg.tz, &tm);
    tm.tm_hour = tm.tm_min = tm.tm_sec = 0;
    tm.tm_isdst = -1;
    const int64_t day0 = (int64_t)mktime(&tm);       // TZ is still the local zone
    HlSunDay s;
    hl_sun_day(day0, cfg.slat, cfg.slon, &s);
    HlSolunar so;
    hl_solunar(day0, cfg.slat, cfg.slon, &so);
    HlMoonPhase ph;
    hl_moon_phase((int64_t)now, &ph);
    auto hm = [](int64_t t, char* b, size_t n) {
        if (!t) { strlcpy(b, "-", n); return; }
        struct tm x;
        trip_localtime((time_t)t, cfg.tz, &x);
        trip_fmt_time12(&x, b, n);
    };
    char a[16], b[16], c[16], d[16];
    hm(s.first_light, a, 16); hm(s.rise, b, 16); hm(s.set, c, 16); hm(s.last_light, d, 16);
    Serial.printf("SKY sun first=%s rise=%s set=%s last=%s\n", a, b, c, d);
    hm(so.moonrise, a, 16); hm(so.moonset, b, 16); hm(so.transit, c, 16);
    Serial.printf("SKY moon %s %.0f%% rise=%s set=%s overhead=%s\n", ph.name, ph.illum * 100, a, b, c);
    for (int i = 0; i < so.n; i++) {
        hm(so.p[i].from, a, 16); hm(so.p[i].to, b, 16);
        Serial.printf("SKY %s %s - %s\n", so.p[i].major ? "major" : "minor", a, b);
    }
}

// "Rick says hi" notes. The URL and token are never echoed.
static bool note_cmd(const char* line) {
    if (!strncmp(line, "note cfg ", 9)) {
        char url[200];
        const char* a = line + 9;
        const char* sp = strchr(a, ' ');
        bool ok = false;
        if (sp && (size_t)(sp - a) < sizeof(url)) {
            memcpy(url, a, sp - a);
            url[sp - a] = '\0';
            ok = home_net_note_cfg(url, sp + 1);
            memset(url, 0, sizeof(url));
        }
        Serial.println(ok ? "note cfg saved" : "NOTE_ERR usage: note cfg https://<relay> <token>");
        return true;
    }
    if (!strcmp(line, "note cfg clear")) { home_net_note_cfg_clear(); Serial.println("note cfg cleared"); return true; }
    if (!strncmp(line, "note show ", 10)) {
        HomeNote n = {};
        snprintf(n.id, sizeof(n.id), "test-%lu", (unsigned long)millis());
        strlcpy(n.from, "Rick", sizeof(n.from));
        // "\n" in the test text = a line break, like the relay's JSON.
        size_t o = 0;
        for (const char* p = line + 10; *p && o + 1 < sizeof(n.text); p++) {
            if (p[0] == '\\' && p[1] == 'n') { n.text[o++] = '\n'; p++; }
            else n.text[o++] = *p;
        }
        n.text[o] = '\0';
        home_ui_note_show(n);
        Serial.println("NOTE shown (tap or PWR to close)");
        return true;
    }
    if (!strcmp(line, "note dismiss")) { home_ui_note_dismiss(); Serial.println("NOTE dismissed"); return true; }
    if (!strcmp(line, "note")) {
        Serial.printf("NOTE configured=%s up=%d last_http=%d seen=\"%s\"\n", home_net_note_configured() ? "yes" : "no",
                      home_ui_note_up(), home_net_note_last_code(), home_net_note_seen_id());
        return true;
    }
    return false;
}

bool trip_serial_cmd(const char* line) {
    if (!strncmp(line, "note", 4) && note_cmd(line)) return true;
    if (!strcmp(line, "info")) { print_info(); return true; }
    if (!strcmp(line, "mem"))  { trip_mem_print(); return true; }
    if (!strcmp(line, "sky"))  { print_sky(); return true; }
    if (!strcmp(line, "fetch")) { home_net_fetch_all(); Serial.println("FETCH queued"); return true; }
    if (!strcmp(line, "tides")) {
        static HlTides t;
        home_net_tides(&t);
        Serial.printf("TIDES station=%s hilo=%u hourly=%u\n", t.station, t.n_hilo, t.n_hourly);
        for (int i = 0; i < t.n_hilo; i++) {
            struct tm x;
            char b[16];
            trip_localtime((time_t)t.hilo[i].t, cfg.tz, &x);
            trip_fmt_time12(&x, b, sizeof(b));
            Serial.printf("  %c %2d/%02d %s %.2f ft\n", t.hilo[i].type, x.tm_mon + 1, x.tm_mday, b, t.hilo[i].ft);
        }
        return true;
    }
    if (!strcmp(line, "setup") || !strcmp(line, "setup start")) { home_portal_start(); Serial.println("SETUP started"); return true; }
    if (!strcmp(line, "setup stop")) { home_portal_stop(); Serial.println("SETUP stopped"); return true; }
    if (!strncmp(line, "wifi add ", 9)) {            // test aid: wifi add <slot 0-2> <ssid> <password>
        const int slot = atoi(line + 9);
        const char* rest = strchr(line + 9, ' ');
        char ssid[33], pass[64];
        if (slot < 0 || slot >= HOME_NETS || !rest || !trip_parse_wifi_add(rest + 1, ssid, sizeof(ssid), pass, sizeof(pass))) {
            Serial.println("WIFI_ERR usage: wifi add <0|1|2> <ssid> <password>  (0 home, 1 iPhone, 2 other)");
            return true;
        }
        HomeCfg c = cfg;
        strlcpy(c.nets[slot].ssid, ssid, sizeof(c.nets[slot].ssid));
        strlcpy(c.nets[slot].pass, pass, sizeof(c.nets[slot].pass));
        memset(pass, 0, sizeof(pass));
        home_cfg_save(c);
        Serial.printf("WIFI_ADDED %d \"%s\"\n", slot, ssid);
        return true;
    }
    if (!strcmp(line, "wifi list")) {
        for (int i = 0; i < HOME_NETS; i++)
            Serial.printf("  %d: \"%s\" (%s)\n", i, cfg.nets[i].ssid, cfg.nets[i].pass[0] ? "password set" : "open/empty");
        return true;
    }
    if (!strcmp(line, "wifi clear")) {
        HomeCfg c = cfg;
        memset(c.nets, 0, sizeof(c.nets));
        home_cfg_save(c);
        Serial.println("WIFI_CLEARED");
        return true;
    }
    if (!strcmp(line, "wifi scan")) {
        if (home_portal_active()) { Serial.println("WIFI_ERR portal running"); return true; }
        const int n = WiFi.scanNetworks();
        Serial.printf("WIFI_SCAN %d\n", n);
        for (int i = 0; i < n; i++) Serial.printf("  \"%s\" rssi=%d ch=%d\n", WiFi.SSID(i).c_str(), WiFi.RSSI(i), WiFi.channel(i));
        WiFi.scanDelete();
        return true;
    }
    if (!strncmp(line, "page ", 5)) {
        static const struct { const char* n; screen_t s; } pages[] = {
            {"rest", SCREEN_TRIP_HOME}, {"home", SCREEN_TRIP_HOME}, {"tides", SCREEN_HOME_TIDES},
            {"fish", SCREEN_HOME_FISH}, {"face", SCREEN_TRIP_FACE}, {"wake", SCREEN_TRIP_WAKE},
            {"game", SCREEN_TRIP_GAME}, {"setup", SCREEN_HOME_SETUP}, {"alarms", SCREEN_TRIP_ALARMSET},
            {"sid", SCREEN_HOME_SID}};
        for (const auto& p : pages)
            if (!strcmp(line + 5, p.n)) { ui_show_screen(p.s); Serial.printf("PAGE %s\n", p.n); return true; }
        Serial.println("PAGE_ERR page home|tides|fish|face|wake|game|setup|alarms");
        return true;
    }
    if (!strcmp(line, "face saver on") || !strcmp(line, "face saver off")) {
        trip_face_set_saver_mode(line[11] == 'n');
        Serial.printf("face: screensaver uses the face: %d\n", trip_face_saver_mode());
        return true;
    }
    if (!strcmp(line, "face")) { ui_show_screen(SCREEN_TRIP_FACE); return true; }
    if (trip_face_serial(line)) return true;
    if (!strcmp(line, "wake")) {
        int h = 0, m = 0;
        const bool set = trip_wake_get(&h, &m);
        const int64_t at = trip_wake_at();
        Serial.printf("WAKE set=%d %02d:%02d rings=%lld in=%llds ringing=%d (beeps only)\n", set, h, m, (long long)at,
                      (long long)(at && trip_clock_ok() ? at - (int64_t)trip_now() : 0), ringing);
        return true;
    }
    if (!strncmp(line, "wake set ", 9)) {
        int h = -1, m = -1;
        if (sscanf(line + 9, "%d:%d", &h, &m) != 2 || h < 0 || h > 23 || m < 0 || m > 59)
            Serial.println("WAKE_ERR usage: wake set HH:MM (24 h)");
        else { trip_wake_set(h, m); Serial.println("WAKE_SET"); }
        return true;
    }
    if (!strcmp(line, "wake clear")) { trip_wake_clear(); Serial.println("WAKE_CLEARED"); return true; }
    if (!strncmp(line, "wake in", 7)) {
        if (!trip_clock_ok()) { Serial.println("WAKE_ERR clock not set (time set <epoch>, or Wi-Fi)"); return true; }
        int n = line[7] ? atoi(line + 7) : 10;
        if (n < 1 || n > 24 * 3600) { Serial.println("WAKE_ERR usage: wake in <seconds>"); return true; }
        wake_test_at = (int64_t)trip_now() + n;
        Serial.printf("WAKE_TEST in %d s\n", n);
        return true;
    }
    if (!strncmp(line, "time set ", 9)) {
        const long long t = atoll(line + 9);
        if (!trip_time_valid(t)) { Serial.println("TIME_ERR epoch seconds (UTC), after 2025"); return true; }
        set_clock((time_t)t, TSRC_MANUAL);
        rtc_hal_write_utc((time_t)t);
        home_ui_refresh();
        Serial.println("TIME_SET");
        return true;
    }
    if (!strcmp(line, "time")) {
        struct tm tm;
        char b[40];
        trip_localtime(trip_now(), cfg.tz, &tm);
        strftime(b, sizeof(b), "%Y-%m-%d %H:%M:%S", &tm);
        Serial.printf("TIME %lld local=%s\n", (long long)trip_now(), b);
        return true;
    }
    if (!strcmp(line, "bright")) { brightness_cycle(); Serial.printf("BRIGHT %u\n", brightness_get()); return true; }
    return false;
}

// ---------------------------------------------------------------------------
// Lifecycle
// ---------------------------------------------------------------------------

void trip_init(void) {
    cfg_load();
    wake_load();
    trip_face_load_settings();
    time_t rtc;
    if (rtc_hal_read_utc(&rtc) && trip_time_valid(rtc)) {
        set_clock(rtc, TSRC_RTC);
        Serial.printf("home: clock from RTC %lld\n", (long long)rtc);
    } else {
        Serial.println("home: RTC has no valid time");
    }
    fs_ok = LittleFS.begin(true, "/littlefs", 4, "spiffs");
    if (!fs_ok) Serial.println("home: LittleFS mount failed - no offline cache");
    trip_mem_mark("home_state");
    home_net_begin();
    trip_mem_mark("net_task");
    home_ui_refresh();
    // Nothing saved yet: straight into setup ("Set me up").
    if (!home_has_networks()) {
        Serial.println("home: no Wi-Fi saved - starting setup");
        home_portal_start();
    }
}

void trip_tick(void) {
    home_portal_tick();
    home_ui_tick();
    if (home_net_take_time_synced()) {
        const time_t now = trip_now();
        if (trip_time_valid(now)) {
            const bool first = time_src != TSRC_SNTP;
            time_src = TSRC_SNTP;
            rtc_hal_write_utc(now);
            if (first) { Serial.printf("home: SNTP time %lld, RTC updated\n", (long long)now); home_ui_refresh(); }
        }
    }
    if (home_net_take_update()) home_ui_refresh();
    {
        static HomeNote n;
        if (home_net_take_note(&n)) home_ui_note_show(n);
    }
    static uint32_t last_alarm_ms = 0;
    if (millis() - last_alarm_ms >= 500) { last_alarm_ms = millis(); alarm_tick(); }
}

#endif

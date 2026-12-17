// Home edition networking: Wi-Fi (up to 3 saved networks, picked by a scan),
// SNTP, and the public data fetches. One request at a time from one task:
//
//   weather   Open-Meteo forecast at the city   plain HTTP   every 15 min
//   spot wind Open-Meteo forecast at the spot   plain HTTP   every 30 min
//   marine    Open-Meteo marine at the spot     plain HTTP   every 60 min
//   tides     NOAA CO-OPS predictions, 8 days   HTTPS        every 12 h (hilo + hourly)
//   water     NOAA CO-OPS latest water temp     HTTPS        every 60 min
//   note      "Rick says hi" note from the relay HTTPS        every 60 s (ETag; only once
//             `note cfg <url> <token>` put the relay base + read-only token in NVS)
//
// HTTPS costs 62-72 KB of heap on this chip (TRIP_BUDDY.md "Memory"), so it is
// guarded like the trip build (70 KB free, 20 KB block) and only ever one
// session exists. Plain HTTP needs a few KB. Results are cached on LittleFS
// (/tides.bin, /wx.bin), so the pages work offline: tides for about 7 days.
//
// Threading: the net task touches Wi-Fi, HTTP, LittleFS (its own files) and
// the shared structs below behind `mx`. Never LVGL.

#include "home.h"
#if TRIP_BUDDY && HOME_EDITION

#include <Arduino.h>
#include <WiFi.h>
#include <NetworkClient.h>
#include <NetworkClientSecure.h>
#include <HTTPClient.h>
#include <LittleFS.h>
#include <esp_heap_caps.h>
#include "esp_sntp.h"
#include "trip_mem.h"
#include "trip_ca.h"          // public Amazon roots (the relay is an AWS Lambda URL)
#include <Preferences.h>

// DigiCert Global Root G2: the root of api.tidesandcurrents.noaa.gov
// (leaf -> DigiCert Global G2 TLS RSA SHA256 2020 CA1 -> this, checked
// 2026-12-16). Public certificate, from the macOS system roots.
static const char NOAA_CA_PEM[] =
    "-----BEGIN CERTIFICATE-----\n"
    "MIIDjjCCAnagAwIBAgIQAzrx5qcRqaC7KGSxHQn65TANBgkqhkiG9w0BAQsFADBh\n"
    "MQswCQYDVQQGEwJVUzEVMBMGA1UEChMMRGlnaUNlcnQgSW5jMRkwFwYDVQQLExB3\n"
    "d3cuZGlnaWNlcnQuY29tMSAwHgYDVQQDExdEaWdpQ2VydCBHbG9iYWwgUm9vdCBH\n"
    "MjAeFw0xMzA4MDExMjAwMDBaFw0zODAxMTUxMjAwMDBaMGExCzAJBgNVBAYTAlVT\n"
    "MRUwEwYDVQQKEwxEaWdpQ2VydCBJbmMxGTAXBgNVBAsTEHd3dy5kaWdpY2VydC5j\n"
    "b20xIDAeBgNVBAMTF0RpZ2lDZXJ0IEdsb2JhbCBSb290IEcyMIIBIjANBgkqhkiG\n"
    "9w0BAQEFAAOCAQ8AMIIBCgKCAQEAuzfNNNx7a8myaJCtSnX/RrohCgiN9RlUyfuI\n"
    "2/Ou8jqJkTx65qsGGmvPrC3oXgkkRLpimn7Wo6h+4FR1IAWsULecYxpsMNzaHxmx\n"
    "1x7e/dfgy5SDN67sH0NO3Xss0r0upS/kqbitOtSZpLYl6ZtrAGCSYP9PIUkY92eQ\n"
    "q2EGnI/yuum06ZIya7XzV+hdG82MHauVBJVJ8zUtluNJbd134/tJS7SsVQepj5Wz\n"
    "tCO7TG1F8PapspUwtP1MVYwnSlcUfIKdzXOS0xZKBgyMUNGPHgm+F6HmIcr9g+UQ\n"
    "vIOlCsRnKPZzFBQ9RnbDhxSJITRNrw9FDKZJobq7nMWxM4MphQIDAQABo0IwQDAP\n"
    "BgNVHRMBAf8EBTADAQH/MA4GA1UdDwEB/wQEAwIBhjAdBgNVHQ4EFgQUTiJUIBiV\n"
    "5uNu5g/6+rkS7QYXjzkwDQYJKoZIhvcNAQELBQADggEBAGBnKJRvDkhj6zHd6mcY\n"
    "1Yl9PMWLSn/pvtsrF9+wX3N3KjITOYFnQoQj8kVnNeyIv/iPsGEMNKSuIEyExtv4\n"
    "NeF22d+mQrvHRAiGfzZ0JFrabA0UWTW98kndth/Jsw1HKj2ZL7tcu7XUIOGZX1NG\n"
    "Fdtom/DzMNU+MeKNhJ7jitralj41E6Vf8PlwUHBHQRFXGU7Aj64GxJUTFy8bJZ91\n"
    "8rGOmaFvE7FBcf6IKshPECBV1/MUReXgRPTqh5Uykw7+U0b6LJ3/iyK5S9kJRaTe\n"
    "pLiaWN0bfVKfjllDiIGknibVb63dDcY3fe0Dkhvld1927jyNxF1WW6LZZm6zNTfl\n"
    "MrY=\n"
    "-----END CERTIFICATE-----\n";

#define TIDES_PATH "/tides.bin"
#define WX_PATH    "/wx.bin"
#define WX_MAGIC   0x57585831u   // "WXX1"

#define WEATHER_EVERY_MS (15UL * 60 * 1000)
#define SPOT_EVERY_MS    (30UL * 60 * 1000)
#define MARINE_EVERY_MS  (60UL * 60 * 1000)
#define WATER_EVERY_MS   (60UL * 60 * 1000)
#define TIDES_EVERY_S    (12 * 3600)
#define TIDES_HOURS      192                 // 8 days from yesterday
#define GAP_MS           2000                // between two requests

#define TLS_MIN_FREE   70000
#define TLS_MIN_BLOCK  20000
#define HTTP_MIN_FREE  30000
#define HTTP_MIN_BLOCK 8000
#define WIFI_MIN_FREE  60000

static SemaphoreHandle_t mx = nullptr;
#define LOCK()   xSemaphoreTake(mx, portMAX_DELAY)
#define UNLOCK() xSemaphoreGive(mx)

static HomeWx     wx_city, wx_spot;
static HomeMarine marine;
static HomeWater  water;
static HlTides    tides;              // ~900 B; the cache, also on flash
static volatile bool updated = false, time_synced = false, connected = false;
static volatile bool kick = false, fetch_all = false, cfg_changed = false;
static volatile bool pause_req = false, paused = false;
static char      cur_ssid[33] = "";
static int       last_good = 0;
static bool      sntp_started = false;
static uint32_t  low_heap_skips = 0;
static int       last_code[6] = {0, 0, 0, 0, 0, 0};
size_t g_home_heap_after_wifi = 0;
size_t g_home_tls_floor = 0;           // lowest free heap seen during an HTTPS request

enum { F_WEATHER = 0, F_SPOT, F_MARINE, F_TIDES, F_WATER, F_NOTE, F_N };
static const char* const F_NAME[F_N] = {"weather", "spot", "marine", "tides", "water", "note"};
#define NOTE_EVERY_MS 60000UL

// "Rick says hi" note. URL base + token live only in NVS ("note"/"url","tok");
// never printed. `note_seen` = the id Sid tapped away; `pend` = a note fetched
// (or restored after a reboot) and not yet tapped away.
static char      note_url[160] = "";      // base, no trailing slash
static char      note_tok[80]  = "";
static char      note_seen[40] = "";
static char      note_etag[80] = "";
static HomeNote  pend = {};
static volatile bool note_new = false;
static uint32_t next_ms[F_N];          // millis() a fetch is due (0 = now)
static uint32_t fail_wait[F_N];

// ---------------------------------------------------------------------------
// Public (main task)
// ---------------------------------------------------------------------------

void home_net_kick(void) { kick = true; }
bool home_net_connected(void) { return connected; }
const char* home_net_ssid(void) { return connected ? cur_ssid : ""; }
bool home_net_take_time_synced(void) { if (!time_synced) return false; time_synced = false; return true; }
bool home_net_take_update(void) { if (!updated) return false; updated = false; return true; }
void home_net_fetch_all(void) { fetch_all = true; kick = true; }
void home_net_cfg_changed(void) { cfg_changed = true; kick = true; }
void home_net_pause(bool on) { pause_req = on; if (!on) kick = true; }
bool home_net_paused(void) { return paused; }

void home_net_get(HomeWx* c, HomeWx* s, HomeMarine* m, HomeWater* w) {
    LOCK();
    if (c) *c = wx_city;
    if (s) *s = wx_spot;
    if (m) *m = marine;
    if (w) *w = water;
    UNLOCK();
}

void home_net_tides(HlTides* out) {
    LOCK();
    memcpy(out, &tides, sizeof(tides));
    UNLOCK();
}

void home_net_print(void) {
    const int64_t now = (int64_t)trip_now();
    LOCK();
    Serial.printf("INFO wifi %s ssid=\"%s\" rssi=%d after_wifi=%u https_floor=%u low_heap_skips=%lu\n",
                  connected ? "up" : "down", connected ? cur_ssid : "", connected ? WiFi.RSSI() : 0,
                  (unsigned)g_home_heap_after_wifi, (unsigned)g_home_tls_floor, (unsigned long)low_heap_skips);
    Serial.printf("INFO last http weather=%d spot=%d marine=%d tides=%d water=%d\n", last_code[0], last_code[1],
                  last_code[2], last_code[3], last_code[4]);
    if (wx_city.has) Serial.printf("INFO weather %.0fF code=%d wind %.0f mph %s, hi %.0f lo %.0f, %llds old\n",
                                   wx_city.temp_f, wx_city.code, wx_city.wind_mph, hl_compass(wx_city.wind_dir),
                                   wx_city.hi_f, wx_city.lo_f, (long long)(now - wx_city.at));
    if (wx_spot.has) Serial.printf("INFO spot wind %.0f mph gust %.0f %s, %.0fF\n", wx_spot.wind_mph, wx_spot.gust_mph,
                                   hl_compass(wx_spot.wind_dir), wx_spot.temp_f);
    if (marine.has) Serial.printf("INFO marine waves %.1f ft %.0f s %s swell %.1f ft %.0f s sst=%.0fF\n", marine.wave_ft,
                                  marine.wave_s, hl_compass(marine.wave_dir), marine.swell_ft, marine.swell_s,
                                  marine.has_sst ? marine.sst_f : -99.0f);
    if (water.has) Serial.printf("INFO water %.1fF (%llds old)\n", water.f, (long long)(now - water.at));
    Serial.printf("INFO tides station=%s hilo=%u hourly=%u fetched=%lld until=%lld (%lld h left)\n", tides.station,
                  tides.n_hilo, tides.n_hourly, (long long)tides.fetched_at, (long long)hl_tide_until(&tides),
                  (long long)((hl_tide_until(&tides) - now) / 3600));
    UNLOCK();
}

// ---------------------------------------------------------------------------
// Caches
// ---------------------------------------------------------------------------

struct WxFile { uint32_t magic; HomeWx city, spot; HomeMarine marine; HomeWater water; };

static void save_wx(void) {
    WxFile f;
    LOCK();
    f.magic = WX_MAGIC; f.city = wx_city; f.spot = wx_spot; f.marine = marine; f.water = water;
    UNLOCK();
    if (File o = LittleFS.open(WX_PATH, "w")) { o.write((const uint8_t*)&f, sizeof(f)); o.close(); }
}

static void load_caches(void) {
    if (File i = LittleFS.open(WX_PATH, "r")) {
        WxFile f;
        if (i.read((uint8_t*)&f, sizeof(f)) == sizeof(f) && f.magic == WX_MAGIC) {
            wx_city = f.city; wx_spot = f.spot; marine = f.marine; water = f.water;
        }
        i.close();
    }
    if (File i = LittleFS.open(TIDES_PATH, "r")) {
        static HlTides t;
        if (i.read((uint8_t*)&t, sizeof(t)) == sizeof(t) && t.magic == HL_TIDE_MAGIC &&
            t.n_hilo <= HL_HILO_MAX && t.n_hourly <= HL_HOURLY_MAX)
            memcpy(&tides, &t, sizeof(t));
        i.close();
    }
    Serial.printf("home: cache tides=%s (%u hilo) weather=%d marine=%d\n", tides.station, tides.n_hilo, wx_city.has,
                  marine.has);
}

// ---------------------------------------------------------------------------
// HTTP
// ---------------------------------------------------------------------------

// A Stream that collects a small body (Open-Meteo) or feeds the NOAA parser.
class Sink : public Stream {
public:
    char*         buf = nullptr;
    size_t        cap = 0, len = 0;
    HlNoaaParser* noaa = nullptr;
    size_t write(uint8_t c) override { return write(&c, 1); }
    size_t write(const uint8_t* d, size_t n) override {
        if (noaa) hl_noaa_feed(noaa, (const char*)d, n);
        if (buf) {
            const size_t k = len + n < cap ? n : cap - len;
            memcpy(buf + len, d, k);
            len += k;
            buf[len] = '\0';
        }
        return n;
    }
    int available() override { return 0; }
    int read() override { return -1; }
    int peek() override { return -1; }
    void flush() override {}
};

static bool heap_ok(bool tls, const char* what) {
    const size_t f = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
    const size_t b = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL);
    if (f >= (tls ? TLS_MIN_FREE : HTTP_MIN_FREE) && b >= (tls ? TLS_MIN_BLOCK : HTTP_MIN_BLOCK)) return true;
    low_heap_skips++;
    Serial.printf("home: low heap, skipping %s (free=%u largest=%u)\n", what, (unsigned)f, (unsigned)b);
    return false;
}

// GET url into sink. Returns the HTTP status (or a negative error).
static int http_get(const char* url, Sink& sink, const char* ca = NOAA_CA_PEM, char* etag = nullptr, size_t etag_n = 0) {
    const bool tls = !strncmp(url, "https://", 8);
    const bool mon = tls && heap_caps_monitor_local_minimum_free_size_start() == ESP_OK;
    int code;
    {
        NetworkClient plain;
        NetworkClientSecure secure;
        if (tls) {
            secure.setCACert(ca);
            secure.setHandshakeTimeout(15);
        }
        HTTPClient http;
        http.setReuse(false);
        http.setTimeout(15000);
        http.setUserAgent("clawd-home/1.0");
        if (!(tls ? http.begin(secure, url) : http.begin(plain, url))) return -100;
        static const char* HDRS[] = {"ETag"};
        if (etag) {
            http.collectHeaders(HDRS, 1);
            if (etag[0]) http.addHeader("If-None-Match", etag);
        }
        code = http.GET();
        if (code == HTTP_CODE_OK) {
            const int n = http.writeToStream(&sink);
            if (n < 0) code = n;
            else if (etag) strlcpy(etag, http.header("ETag").c_str(), etag_n);
        }
        http.end();
    }
    if (mon) {
        const size_t lo = heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL);
        heap_caps_monitor_local_minimum_free_size_stop();
        if (!g_home_tls_floor || lo < g_home_tls_floor) g_home_tls_floor = lo;
    }
    return code;
}

// ---- Open-Meteo ----
static bool parse_wx(const char* j, HomeWx* o) {
    double v;
    HomeWx w = {};
    if (!hl_json_num(j, "current", "temperature_2m", 0, &v)) return false;
    w.temp_f = (float)v;
    w.code = hl_json_num(j, "current", "weather_code", 0, &v) ? (int)v : -1;
    w.wind_mph = hl_json_num(j, "current", "wind_speed_10m", 0, &v) ? (float)v : 0;
    w.wind_dir = hl_json_num(j, "current", "wind_direction_10m", 0, &v) ? (float)v : 0;
    w.gust_mph = hl_json_num(j, "current", "wind_gusts_10m", 0, &v) ? (float)v : 0;
    w.is_day = hl_json_num(j, "current", "is_day", 0, &v) ? v != 0 : true;
    double hi, lo;
    w.has_hilo = hl_json_num(j, "daily", "temperature_2m_max", 0, &hi) && hl_json_num(j, "daily", "temperature_2m_min", 0, &lo);
    if (w.has_hilo) { w.hi_f = (float)hi; w.lo_f = (float)lo; }
    w.has = true;
    w.at = (int64_t)trip_now();
    *o = w;
    return true;
}

static bool parse_marine(const char* j, HomeMarine* o) {
    double v;
    HomeMarine m = {};
    if (!hl_json_num(j, "current", "wave_height", 0, &v)) return false;
    m.wave_ft = (float)v;
    m.wave_s = hl_json_num(j, "current", "wave_period", 0, &v) ? (float)v : 0;
    m.wave_dir = hl_json_num(j, "current", "wave_direction", 0, &v) ? (float)v : 0;
    m.swell_ft = hl_json_num(j, "current", "swell_wave_height", 0, &v) ? (float)v : 0;
    m.swell_s = hl_json_num(j, "current", "swell_wave_period", 0, &v) ? (float)v : 0;
    m.has_sst = hl_json_num(j, "current", "sea_surface_temperature", 0, &v);
    if (m.has_sst) m.sst_f = (float)v;
    m.has = true;
    m.at = (int64_t)trip_now();
    *o = m;
    return true;
}

static int fetch_small(int which, const char* url) {
    if (!heap_ok(false, F_NAME[which])) return -200;
    Sink s;
    s.cap = 3072;
    s.buf = (char*)malloc(s.cap + 1);
    if (!s.buf) return -201;
    s.buf[0] = '\0';
    const int code = http_get(url, s);
    bool ok = false;
    if (code == 200) {
        if (which == F_MARINE) {
            HomeMarine m;
            if ((ok = parse_marine(s.buf, &m))) { LOCK(); marine = m; UNLOCK(); }
        } else {
            HomeWx w;
            if ((ok = parse_wx(s.buf, &w))) { LOCK(); (which == F_WEATHER ? wx_city : wx_spot) = w; UNLOCK(); }
        }
        if (!ok) Serial.printf("home: %s: unexpected body (%u B)\n", F_NAME[which], (unsigned)s.len);
    }
    free(s.buf);
    return ok ? 200 : (code == 200 ? -202 : code);
}

// ---- NOAA ----
static void cb_hilo(void* ctx, int64_t t, float v, char type) {
    HlTides* td = (HlTides*)ctx;
    if ((type == 'H' || type == 'L') && td->n_hilo < HL_HILO_MAX) td->hilo[td->n_hilo++] = HlTideEvt{t, v, type};
}
static void cb_hourly(void* ctx, int64_t t, float v, char) {
    HlTides* td = (HlTides*)ctx;
    if (!td->n_hourly) td->hourly_t0 = t;
    else if (t != td->hourly_t0 + (int64_t)td->n_hourly * 3600) return;   // keep it evenly spaced
    if (td->n_hourly < HL_HOURLY_MAX) td->hourly[td->n_hourly++] = (int16_t)lroundf(v * 100.0f);
}
static void cb_latest(void* ctx, int64_t t, float v, char) {
    HomeWater* w = (HomeWater*)ctx;
    w->has = true; w->at = t; w->f = v;
}

static int fetch_tides(const char* station) {
    if (!trip_clock_ok()) return -300;                     // the URL needs today's date
    if (!heap_ok(true, "tides")) return -200;
    HlTides* t = (HlTides*)calloc(1, sizeof(HlTides));
    if (!t) return -201;
    int y, m, d;
    hl_ymd((int64_t)trip_now() - 86400, &y, &m, &d);       // from yesterday: the curve has a past side
    char url[360];
    HlNoaaParser p;
    Sink s;
    s.noaa = &p;
    hl_url_noaa_tides(url, sizeof(url), station, y, m, d, TIDES_HOURS, "hilo");
    hl_noaa_init(&p, cb_hilo, t);
    int code = http_get(url, s);
    if (code == 200 && (p.error || t->n_hilo < 4)) code = -301;
    if (code == 200) {
        vTaskDelay(pdMS_TO_TICKS(GAP_MS));
        if (!heap_ok(true, "tides hourly")) code = -200;
        else {
            hl_url_noaa_tides(url, sizeof(url), station, y, m, d, TIDES_HOURS, "h");
            hl_noaa_init(&p, cb_hourly, t);
            const int c2 = http_get(url, s);
            // Hourly is optional (subordinate stations only have hilo): the
            // curve falls back to a cosine between highs and lows.
            if (c2 != 200 || p.error) { t->n_hourly = 0; Serial.printf("home: tides hourly -> %d (using hilo)\n", c2); }
        }
    }
    if (code == 200) {
        t->magic = HL_TIDE_MAGIC;
        strlcpy(t->station, station, sizeof(t->station));
        t->fetched_at = (int64_t)trip_now();
        LOCK();
        memcpy(&tides, t, sizeof(tides));
        UNLOCK();
        if (File o = LittleFS.open(TIDES_PATH, "w")) { o.write((const uint8_t*)t, sizeof(*t)); o.close(); }
        Serial.printf("home: tides %s: %u highs/lows, %u hourly\n", station, t->n_hilo, t->n_hourly);
    }
    free(t);
    return code;
}

static int fetch_water(const char* station) {
    if (!heap_ok(true, "water")) return -200;
    char url[300];
    hl_url_noaa_latest(url, sizeof(url), station, "water_temperature");
    HomeWater w = {};
    HlNoaaParser p;
    hl_noaa_init(&p, cb_latest, &w);
    Sink s;
    s.noaa = &p;
    int code = http_get(url, s);
    if (code == 200 && (!w.has || p.error)) code = -301;
    if (code == 200) { LOCK(); water = w; UNLOCK(); }
    return code;
}

// ---- Note ----
static int fetch_note(void) {
    if (!heap_ok(true, "note")) return -200;
    static char url[260];
    snprintf(url, sizeof(url), "%s/sid/note?k=%s", note_url, note_tok);
    Sink s;
    s.cap = 2048;
    s.buf = (char*)malloc(s.cap + 1);
    if (!s.buf) return -201;
    s.buf[0] = '\0';
    int code = http_get(url, s, TRIP_CA_PEM, note_etag, sizeof(note_etag));
    memset(url, 0, sizeof(url));
    if (code == 200) {
        HomeNote n = {};
        if (hl_json_str(s.buf, "id", n.id, sizeof(n.id)) && n.id[0] && hl_json_str(s.buf, "text", n.text, sizeof(n.text))) {
            if (!hl_json_str(s.buf, "from", n.from, sizeof(n.from)) || !n.from[0]) strlcpy(n.from, "Rick", sizeof(n.from));
            LOCK();
            const bool fresh = strcmp(n.id, note_seen) != 0 && strcmp(n.id, pend.id) != 0;
            if (fresh) { pend = n; note_new = true; }
            UNLOCK();
            Serial.printf("home: note %s\n", fresh ? "NEW" : "already seen");
        } else {
            code = -202;
            note_etag[0] = '\0';
        }
    } else if (code == 304 || code == 404) {
        code = 200;                                   // unchanged / no note: fine
    }
    free(s.buf);
    return code;
}

// ---------------------------------------------------------------------------
// Wi-Fi
// ---------------------------------------------------------------------------

static void on_time_sync(struct timeval* tv) { (void)tv; time_synced = true; }

static void start_sntp(void) {
    if (sntp_started) return;
    if (esp_sntp_enabled()) esp_sntp_stop();
    esp_sntp_setoperatingmode(ESP_SNTP_OPMODE_POLL);
    esp_sntp_setservername(0, "pool.ntp.org");
    esp_sntp_setservername(1, "time.google.com");
    esp_sntp_setservername(2, "time.cloudflare.com");
    sntp_set_time_sync_notification_cb(on_time_sync);
    esp_sntp_init();
    sntp_started = true;
}

// Scan, then try the saved networks that are in range first (the last one
// that worked, then by signal), then the rest (a hidden SSID never shows in a
// scan). ~12 s per network.
static bool wifi_connect(void) {
    const HomeCfg& cfg = home_cfg();
    HomeNet list[HOME_NETS];
    const char* names[HOME_NETS];
    int n = 0, idx[HOME_NETS];
    for (int i = 0; i < HOME_NETS; i++)
        if (cfg.nets[i].ssid[0]) { list[n] = cfg.nets[i]; idx[n] = i; names[n] = list[n].ssid; n++; }
    if (!n) return false;

    WiFi.persistent(false);                 // never copy credentials into the IDF's own NVS area
    if (!WiFi.mode(WIFI_STA)) { Serial.println("home: WiFi.mode(STA) failed (low memory?)"); return false; }
    WiFi.setSleep(true);
    WiFi.setAutoReconnect(false);
    WiFi.setHostname("clawd");

    const int found = WiFi.scanNetworks(false, false);
    const char* heard[24];
    int rssi[24], nh = 0;
    static char heard_buf[24][33];
    for (int k = 0; k < found && nh < 24; k++) {
        strlcpy(heard_buf[nh], WiFi.SSID(k).c_str(), sizeof(heard_buf[0]));
        heard[nh] = heard_buf[nh];
        rssi[nh] = WiFi.RSSI(k);
        nh++;
    }
    WiFi.scanDelete();
    int lg = -1;
    for (int k = 0; k < n; k++) if (idx[k] == last_good) lg = k;
    int order[HOME_NETS];
    hl_try_order(names, n, lg, heard, rssi, nh, order);
    Serial.printf("home: scan heard %d networks\n", found);

    for (int o = 0; o < n; o++) {
        const int k = order[o];
        Serial.printf("home: Wi-Fi trying \"%s\"\n", list[k].ssid);
        WiFi.begin(list[k].ssid, list[k].pass[0] ? list[k].pass : nullptr);
        const uint32_t t0 = millis();
        while (WiFi.status() != WL_CONNECTED && millis() - t0 < 12000) {
            if (WiFi.status() == WL_CONNECT_FAILED && millis() - t0 > 3000) break;
            if (pause_req) break;
            vTaskDelay(pdMS_TO_TICKS(250));
        }
        if (WiFi.status() == WL_CONNECTED) {
            last_good = idx[k];
            LOCK();
            strlcpy(cur_ssid, list[k].ssid, sizeof(cur_ssid));
            UNLOCK();
            connected = true;
            g_home_heap_after_wifi = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
            trip_mem_mark("wifi_up");
            Serial.printf("home: Wi-Fi up \"%s\" rssi=%d free=%u\n", list[k].ssid, WiFi.RSSI(),
                          (unsigned)g_home_heap_after_wifi);
            start_sntp();
            return true;
        }
        Serial.printf("home: Wi-Fi \"%s\" failed, status=%d\n", list[k].ssid, (int)WiFi.status());
        WiFi.disconnect(false, false);
        if (pause_req) return false;
        vTaskDelay(pdMS_TO_TICKS(200));
    }
    return false;
}

// ---------------------------------------------------------------------------
// Task
// ---------------------------------------------------------------------------

static bool due(int f) { return (int32_t)(millis() - next_ms[f]) >= 0; }

static void done(int f, int code, uint32_t every_ms) {
    last_code[f] = code;
    if (f != F_NOTE || code != 200) Serial.printf("home: %s -> %d\n", F_NAME[f], code);
    if (code == 200) {
        fail_wait[f] = 0;
        next_ms[f] = millis() + every_ms;
        updated = true;
        if (f != F_TIDES && f != F_NOTE) save_wx();
    } else {
        // 1, 2, 4 ... 30 min after a failure (not found / server trouble); the note 5 min at most.
        const uint32_t cap = f == F_NOTE ? 5UL * 60 * 1000 : 30UL * 60 * 1000;
        fail_wait[f] = fail_wait[f] ? fail_wait[f] * 2 : 60000;
        if (fail_wait[f] > cap) fail_wait[f] = cap;
        next_ms[f] = millis() + fail_wait[f];
    }
}

static bool tides_stale(const HomeCfg& c) {
    if (!trip_clock_ok()) return false;
    const int64_t now = (int64_t)trip_now();
    LOCK();
    const bool stale = tides.magic != HL_TIDE_MAGIC || strcmp(tides.station, c.station) != 0 ||
                       now - tides.fetched_at >= TIDES_EVERY_S || hl_tide_until(&tides) < now + 5 * 86400;
    UNLOCK();
    return stale;
}

// One fetch per call (the first one due). True if it made a request.
static bool fetch_next(void) {
    const HomeCfg& c = home_cfg();
    if (due(F_NOTE) && note_url[0] && note_tok[0]) { done(F_NOTE, fetch_note(), NOTE_EVERY_MS); return true; }
    if (due(F_WEATHER)) { char u[400]; hl_url_weather(u, sizeof(u), c.lat, c.lon); done(F_WEATHER, fetch_small(F_WEATHER, u), WEATHER_EVERY_MS); return true; }
    if (due(F_TIDES) && hl_station_ok(c.station) && tides_stale(c)) {
        done(F_TIDES, fetch_tides(c.station), 60UL * 60 * 1000);
        return true;
    }
    if (due(F_MARINE)) { char u[400]; hl_url_marine(u, sizeof(u), c.slat, c.slon); done(F_MARINE, fetch_small(F_MARINE, u), MARINE_EVERY_MS); return true; }
    if (due(F_SPOT)) { char u[400]; hl_url_weather(u, sizeof(u), c.slat, c.slon); done(F_SPOT, fetch_small(F_SPOT, u), SPOT_EVERY_MS); return true; }
    if (due(F_WATER) && hl_station_ok(c.met)) { done(F_WATER, fetch_water(c.met), WATER_EVERY_MS); return true; }
    return false;
}

static void net_task(void*) {
    uint32_t backoff_ms = 0, next_try_ms = 0;
    vTaskDelay(pdMS_TO_TICKS(2500));
    for (;;) {
        // The setup portal owns the radio.
        if (pause_req) {
            if (!paused) {
                if (connected || WiFi.getMode() != WIFI_OFF) { WiFi.disconnect(true, false); WiFi.mode(WIFI_OFF); }
                connected = false;
                paused = true;
                Serial.println("home: net paused (setup portal)");
            }
            vTaskDelay(pdMS_TO_TICKS(200));
            continue;
        }
        if (paused) { paused = false; backoff_ms = 0; next_try_ms = 0; }

        if (cfg_changed) {
            cfg_changed = false;
            if (connected) { WiFi.disconnect(true, false); connected = false; }
            for (int f = 0; f < F_N; f++) { next_ms[f] = millis(); fail_wait[f] = 0; }
            next_try_ms = 0;
        }
        if (fetch_all) {
            fetch_all = false;
            for (int f = 0; f < F_N; f++) { next_ms[f] = millis(); fail_wait[f] = 0; }
            LOCK();
            tides.fetched_at = 0;                     // makes it stale
            UNLOCK();
        }
        if (!home_has_networks()) { vTaskDelay(pdMS_TO_TICKS(1000)); continue; }

        if (WiFi.status() != WL_CONNECTED) {
            if (connected) {
                Serial.println("home: Wi-Fi lost");
                connected = false;
                backoff_ms = 5000;                     // first retry soon after a drop
                next_try_ms = millis() + backoff_ms;
            }
            if ((int32_t)(millis() - next_try_ms) >= 0 || kick) {
                kick = false;
                if (!heap_ok(false, "Wi-Fi") || heap_caps_get_free_size(MALLOC_CAP_INTERNAL) < WIFI_MIN_FREE ||
                    !wifi_connect()) {
                    if (!pause_req) WiFi.mode(WIFI_OFF);   // radio off between tries frees ~40 KB
                    backoff_ms = backoff_ms ? backoff_ms * 2 : 15000;
                    if (backoff_ms > 60000) backoff_ms = 60000;   // a hotspot may only be up briefly
                    next_try_ms = millis() + backoff_ms;
                    Serial.printf("home: no Wi-Fi, retry in %lus\n", (unsigned long)(backoff_ms / 1000));
                } else {
                    backoff_ms = 0;
                    updated = true;                    // the Wi-Fi line on Home
                }
            }
            vTaskDelay(pdMS_TO_TICKS(500));
            continue;
        }
        kick = false;
        if (fetch_next()) vTaskDelay(pdMS_TO_TICKS(GAP_MS));
        else              vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

static void note_load(void) {
    Preferences p;
    if (!p.begin("note", true)) return;
    p.getString("url", note_url, sizeof(note_url));
    p.getString("tok", note_tok, sizeof(note_tok));
    p.getString("seen", note_seen, sizeof(note_seen));
    p.getString("pid", pend.id, sizeof(pend.id));
    p.getString("pfrom", pend.from, sizeof(pend.from));
    p.getString("ptext", pend.text, sizeof(pend.text));
    p.end();
    if (pend.id[0] && strcmp(pend.id, note_seen) != 0) note_new = true;   // not tapped away before the reboot
    else pend.id[0] = '\0';
    Serial.printf("home: note %s%s\n", note_url[0] && note_tok[0] ? "configured" : "not configured",
                  note_new ? ", one waiting" : "");
}

bool home_net_note_cfg(const char* url, const char* tok) {
    if (strncmp(url, "https://", 8) != 0 || strlen(url) >= sizeof(note_url) || !tok[0] || strlen(tok) >= sizeof(note_tok))
        return false;
    LOCK();
    strlcpy(note_url, url, sizeof(note_url));
    size_t n = strlen(note_url);
    while (n > 8 && note_url[n - 1] == '/') note_url[--n] = '\0';
    strlcpy(note_tok, tok, sizeof(note_tok));
    note_etag[0] = '\0';
    UNLOCK();
    Preferences p;
    if (!p.begin("note", false)) return false;
    p.putString("url", note_url);
    p.putString("tok", note_tok);
    p.end();
    next_ms[F_NOTE] = millis();
    fail_wait[F_NOTE] = 0;
    kick = true;
    return true;
}

void home_net_note_cfg_clear(void) {
    LOCK();
    note_url[0] = note_tok[0] = note_etag[0] = '\0';
    UNLOCK();
    Preferences p;
    if (p.begin("note", false)) { p.remove("url"); p.remove("tok"); p.end(); }
}

bool home_net_note_configured(void) { return note_url[0] && note_tok[0]; }

bool home_net_take_note(HomeNote* out) {
    if (!note_new) return false;
    LOCK();
    note_new = false;
    *out = pend;
    UNLOCK();
    // Keep it across a reboot until it is tapped away.
    Preferences p;
    if (p.begin("note", false)) {
        p.putString("pid", out->id);
        p.putString("pfrom", out->from);
        p.putString("ptext", out->text);
        p.end();
    }
    return out->id[0] != '\0';
}

void home_net_note_seen(const char* id) {
    LOCK();
    strlcpy(note_seen, id, sizeof(note_seen));
    if (!strcmp(pend.id, id)) memset(&pend, 0, sizeof(pend));
    UNLOCK();
    Preferences p;
    if (p.begin("note", false)) {
        p.putString("seen", id);
        p.remove("pid");
        p.remove("pfrom");
        p.remove("ptext");
        p.end();
    }
}

const char* home_net_note_seen_id(void) { return note_seen; }
int home_net_note_last_code(void) { return last_code[F_NOTE]; }

void home_net_begin(void) {
    mx = xSemaphoreCreateMutex();
    load_caches();
    note_load();
    for (int f = 0; f < F_N; f++) next_ms[f] = millis();
    // 8 KB covers an mbedTLS RSA-2048 handshake on RISC-V (as in the trip build).
    xTaskCreate(net_task, "home_net", 8192, nullptr, 1, nullptr);
}

#endif

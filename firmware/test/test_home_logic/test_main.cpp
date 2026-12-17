// Host unit test for home_logic.h (Sid edition): sun / moon / solunar math
// against USNO's published times for Pacifica, the NOAA tide parser and level
// interpolation, Open-Meteo number extraction, URLs, the Wi-Fi try order and
// the setup QR string. No Arduino / LVGL deps:
//
//   c++ -std=c++17 -I ../../src test_main.cpp -o t && ./t

#include "home_logic.h"
#include <cstdio>
#include <cstring>

static int failures = 0, checks = 0;
#define CHECK(cond)                                                            \
    do {                                                                       \
        ++checks;                                                              \
        if (!(cond)) { printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); ++failures; } \
    } while (0)
#define CHECK_STR(a, b)                                                        \
    do {                                                                       \
        ++checks;                                                              \
        if (strcmp((a), (b)) != 0) { printf("FAIL %s:%d  \"%s\" != \"%s\"\n", __FILE__, __LINE__, (a), (b)); ++failures; } \
    } while (0)

static const double LAT = 37.633, LON = -122.495;   // Pacifica Pier

// UTC epoch for a PST (UTC-8) wall-clock time.
static int64_t pst(int y, int m, int d, int h, int mi) { return hl_days_from_civil(y, m, d) * 86400 + (h + 8) * 3600 + mi * 60; }

static void near(int64_t got, int64_t want, int tol_s, const char* what) {
    ++checks;
    const long long d = (long long)(got - want);
    if (got == 0 || d > tol_s || d < -tol_s) {
        printf("FAIL %s: off by %llds (got %lld want %lld)\n", what, d, (long long)got, (long long)want);
        ++failures;
    }
}

static void test_sun(void) {
    // USNO, 2026-12-16, 37.633 N 122.495 W, zone -8: civil twilight 06:49,
    // rise 07:18, set 16:53, end civil twilight 17:22.
    HlSunDay s;
    hl_sun_day(pst(2026, 12, 16, 0, 0), LAT, LON, &s);
    near(s.first_light, pst(2026, 12, 16, 6, 49), 120, "first light 12-16");
    near(s.rise, pst(2026, 12, 16, 7, 18), 120, "sunrise 12-16");
    near(s.set, pst(2026, 12, 16, 16, 53), 120, "sunset 12-16");
    near(s.last_light, pst(2026, 12, 16, 17, 22), 120, "last light 12-16");
    // 2026-06-21 (zone -8 standard time): 04:18 / 04:49 / 19:35 / 20:06.
    hl_sun_day(pst(2026, 6, 21, 0, 0), LAT, LON, &s);
    near(s.first_light, pst(2026, 6, 21, 4, 18), 120, "first light 06-21");
    near(s.rise, pst(2026, 6, 21, 4, 49), 120, "sunrise 06-21");
    near(s.set, pst(2026, 6, 21, 19, 35), 120, "sunset 06-21");
}

static void test_moon(void) {
    // USNO 2026-12-16: rise 11:54, upper transit 17:58, 46 % lit (waxing crescent; first quarter 21:42).
    HlSolunar so;
    hl_solunar(pst(2026, 12, 16, 0, 0), LAT, LON, &so);
    near(so.moonrise, pst(2026, 12, 16, 11, 54), 300, "moonrise 12-16");
    near(so.transit, pst(2026, 12, 16, 17, 58), 300, "moon transit 12-16");
    CHECK(so.moonset == 0);                       // no moonset that day (USNO lists none)
    // Majors: transit +-1 h (and the underfoot one around 05:3x); minors: rise +-30 min.
    int majors = 0, minors = 0;
    for (int i = 0; i < so.n; i++) {
        CHECK(so.p[i].to > so.p[i].from);
        if (i) CHECK(so.p[i].from >= so.p[i - 1].from);
        so.p[i].major ? majors++ : minors++;
    }
    CHECK(majors == 2);
    CHECK(minors == 1);
    // 2026-12-20: set 03:34, rise 13:47, upper transit 21:13.
    hl_solunar(pst(2026, 12, 20, 0, 0), LAT, LON, &so);
    near(so.moonset, pst(2026, 12, 20, 3, 34), 300, "moonset 12-20");
    near(so.moonrise, pst(2026, 12, 20, 13, 47), 300, "moonrise 12-20");
    near(so.transit, pst(2026, 12, 20, 21, 13), 300, "moon transit 12-20");

    HlMoonPhase ph;
    hl_moon_phase(pst(2026, 12, 16, 12, 0), &ph);
    CHECK(ph.illum > 0.40 && ph.illum < 0.55);
    CHECK(ph.age_deg > 70 && ph.age_deg < 100);
    // USNO phases Dec 2026: new 9th 00:52 UTC, full 24th 01:28 UTC, first quarter 17th 05:42 UTC.
    const int64_t newm = hl_days_from_civil(2026, 12, 9) * 86400 + 52 * 60;
    const int64_t full = hl_days_from_civil(2026, 12, 24) * 86400 + 3600 + 28 * 60;
    const int64_t fq = hl_days_from_civil(2026, 12, 17) * 86400 + 5 * 3600 + 42 * 60;
    hl_moon_phase(newm, &ph);
    CHECK_STR(ph.name, "New moon");
    CHECK(ph.illum < 0.01);
    hl_moon_phase(full, &ph);
    CHECK_STR(ph.name, "Full moon");
    CHECK(ph.illum > 0.99);
    hl_moon_phase(fq, &ph);
    CHECK_STR(ph.name, "First quarter");
    CHECK(ph.illum > 0.45 && ph.illum < 0.55);
    hl_moon_phase(full + 6 * 86400, &ph);
    CHECK_STR(ph.name, "Waning gibbous");
    hl_moon_phase(full + 10 * 86400, &ph);
    CHECK_STR(ph.name, "Waning crescent");
}

// Samples of what api.tidesandcurrents.noaa.gov returned for 9414131 on 2026-12-16.
static const char* HILO =
    "{ \"predictions\" : [\n"
    "{\"t\":\"2026-12-16 04:52\", \"v\":\"0.726\", \"type\":\"L\"},{\"t\":\"2026-12-16 12:06\", \"v\":\"4.627\", \"type\":\"H\"},"
    "{\"t\":\"2026-12-16 18:09\", \"v\":\"2.704\", \"type\":\"L\"},{\"t\":\"2026-12-16 22:57\", \"v\":\"3.822\", \"type\":\"H\"},"
    "{\"t\":\"2026-12-17 05:33\", \"v\":\"1.133\", \"type\":\"L\"}\n]}";
static const char* HOURLY =
    "{ \"predictions\" : [\n"
    "{\"t\":\"2026-12-16 00:00\", \"v\":\"3.529\"},{\"t\":\"2026-12-16 01:00\", \"v\":\"3.098\"},"
    "{\"t\":\"2026-12-16 02:00\", \"v\":\"2.401\"}\n]}";

static void add_hilo(void* ctx, int64_t t, float v, char type) {
    HlTides* td = (HlTides*)ctx;
    if (td->n_hilo < HL_HILO_MAX) td->hilo[td->n_hilo++] = HlTideEvt{t, v, type};
}
static void add_hourly(void* ctx, int64_t t, float v, char) {
    HlTides* td = (HlTides*)ctx;
    if (!td->n_hourly) td->hourly_t0 = t;
    if (td->n_hourly < HL_HOURLY_MAX) td->hourly[td->n_hourly++] = (int16_t)lroundf(v * 100.0f);
}

static void test_tides(void) {
    CHECK(hl_parse_noaa_time("2026-12-16 04:52") == 1797396720LL);
    CHECK(hl_parse_noaa_time("garbage") == -1);
    HlTides td;
    memset(&td, 0, sizeof(td));
    HlNoaaParser p;
    hl_noaa_init(&p, add_hilo, &td);
    // Feed in awkward pieces, like a network stream.
    for (size_t i = 0, n = strlen(HILO); i < n; i += 7) hl_noaa_feed(&p, HILO + i, n - i < 7 ? n - i : 7);
    CHECK(!p.error);
    CHECK(td.n_hilo == 5);
    CHECK(td.hilo[1].type == 'H' && fabsf(td.hilo[1].ft - 4.627f) < 1e-4f);
    CHECK(td.hilo[0].t == hl_parse_noaa_time("2026-12-16 04:52"));
    hl_noaa_init(&p, add_hourly, &td);
    hl_noaa_feed(&p, HOURLY, strlen(HOURLY));
    CHECK(td.n_hourly == 3 && td.hourly[0] == 353 && td.hourly[2] == 240);

    // Next event after 10:00 UTC is the 12:06 high.
    const int64_t t10 = hl_parse_noaa_time("2026-12-16 10:00");
    const int i = hl_tide_next(&td, t10);
    CHECK(i == 1 && td.hilo[i].type == 'H');
    // Level: from the hourly data at 00:30 (linear), cosine between events at 08:29.
    float ft = 0;
    CHECK(hl_tide_level(&td, hl_parse_noaa_time("2026-12-16 00:30"), &ft) && fabsf(ft - 3.3135f) < 0.01f);
    const int64_t mid = (td.hilo[0].t + td.hilo[1].t) / 2;
    CHECK(hl_tide_level(&td, mid, &ft) && fabsf(ft - (0.726f + 4.627f) / 2) < 0.01f);
    CHECK(hl_tide_level(&td, td.hilo[1].t, &ft) && fabsf(ft - 4.627f) < 0.01f);
    CHECK(!hl_tide_level(&td, hl_parse_noaa_time("2026-12-20 00:00"), &ft));
    CHECK(hl_tide_until(&td) == td.hilo[4].t);

    // An error body yields no records and sets the flag.
    HlTides e;
    memset(&e, 0, sizeof(e));
    hl_noaa_init(&p, add_hilo, &e);
    const char* err = "{\"error\": {\"message\":\"No Predictions data was found.\"}}";
    hl_noaa_feed(&p, err, strlen(err));
    CHECK(p.error && e.n_hilo == 0);
}

static void test_openmeteo(void) {
    const char* w =
        "{\"latitude\":37.763283,\"current_units\":{\"time\":\"unixtime\",\"temperature_2m\":\"°F\",\"weather_code\":\"wmo code\"},"
        "\"current\":{\"time\":1797472800,\"interval\":900,\"temperature_2m\":51.0,\"weather_code\":0,\"wind_speed_10m\":3.2,"
        "\"wind_direction_10m\":311,\"wind_gusts_10m\":4.3,\"is_day\":0},"
        "\"daily_units\":{\"time\":\"unixtime\"},\"daily\":{\"time\":[1797465600],\"temperature_2m_max\":[59.8],"
        "\"temperature_2m_min\":[45.1],\"weather_code\":[45]}}";
    double v = 0;
    CHECK(hl_json_num(w, "current", "temperature_2m", 0, &v) && v == 51.0);
    CHECK(hl_json_num(w, "current", "weather_code", 0, &v) && v == 0);
    CHECK(hl_json_num(w, "current", "wind_direction_10m", 0, &v) && v == 311);
    CHECK(hl_json_num(w, "daily", "temperature_2m_max", 0, &v) && fabs(v - 59.8) < 1e-9);
    CHECK(hl_json_num(w, "daily", "weather_code", 0, &v) && v == 45);
    CHECK(!hl_json_num(w, "daily", "temperature_2m_max", 1, &v));
    CHECK(!hl_json_num(w, "current", "wave_height", 0, &v));
    CHECK(!hl_json_num(w, "hourly", "temperature_2m", 0, &v));
    const char* m = "{\"current\":{\"time\":1797472800,\"wave_height\":5.512,\"wave_period\":11.45,"
                    "\"swell_wave_height\":null,\"sea_surface_temperature\":63.0}}";
    CHECK(hl_json_num(m, "current", "wave_height", 0, &v) && fabs(v - 5.512) < 1e-9);
    CHECK(!hl_json_num(m, "current", "swell_wave_height", 0, &v));   // null
    CHECK(hl_json_num(m, "current", "sea_surface_temperature", 0, &v) && v == 63.0);
    // NOAA "latest" water temperature body.
    const char* wt = "{\"metadata\":{\"id\":\"9414290\"},\"data\":[{\"t\":\"2026-12-16 23:54\", \"v\":\"54.1\", \"f\":\"0,0,0\"}]}";
    HlTides td;
    memset(&td, 0, sizeof(td));
    HlNoaaParser p;
    hl_noaa_init(&p, add_hilo, &td);
    hl_noaa_feed(&p, wt, strlen(wt));
    CHECK(td.n_hilo == 1 && fabsf(td.hilo[0].ft - 54.1f) < 1e-4f);
}

static void test_misc(void) {
    char b[400];
    hl_url_noaa_tides(b, sizeof(b), "9414131", 2026, 12, 15, 192, "hilo");
    CHECK(strstr(b, "https://api.tidesandcurrents.noaa.gov/api/prod/datagetter?product=predictions") == b);
    CHECK(strstr(b, "begin_date=20261215&range=192") && strstr(b, "station=9414131") && strstr(b, "interval=hilo"));
    hl_url_weather(b, sizeof(b), 37.7749, -122.4194);
    CHECK(strstr(b, "http://api.open-meteo.com/v1/forecast?latitude=37.7749&longitude=-122.4194") == b);
    hl_url_marine(b, sizeof(b), LAT, LON);
    CHECK(strstr(b, "http://marine-api.open-meteo.com/") == b);
    CHECK(hl_station_ok("9414131") && !hl_station_ok("941413") && !hl_station_ok("94141a1"));
    CHECK_STR(hl_compass(311), "NW");
    CHECK_STR(hl_compass(359), "N");
    CHECK_STR(hl_compass(180), "S");
    hl_wifi_qr("Clawd-Setup", b, sizeof(b));
    CHECK_STR(b, "WIFI:T:nopass;S:Clawd-Setup;;");
    hl_wifi_qr("a;b", b, sizeof(b));
    CHECK_STR(b, "WIFI:T:nopass;S:a\\;b;;");
    int y, m, d;
    hl_ymd(1797396720LL, &y, &m, &d);
    CHECK(y == 2026 && m == 12 && d == 16);

    // Try order: heard ones first (last good first, then signal), then unheard.
    const char* saved[3] = {"Home", "Sid's iPhone", "Cabin"};
    const char* heard[3] = {"Neighbor", "Cabin", "Sid's iPhone"};
    const int rssi[3] = {-40, -70, -50};
    int order[3];
    CHECK(hl_try_order(saved, 3, 0, heard, rssi, 3, order) == 3);
    CHECK(order[0] == 1 && order[1] == 2 && order[2] == 0);   // iPhone (-50), Cabin (-70), Home (not heard)
    hl_try_order(saved, 3, 2, heard, rssi, 3, order);
    CHECK(order[0] == 2 && order[1] == 1 && order[2] == 0);   // Cabin worked last
    hl_try_order(saved, 3, 0, heard, rssi, 0, order);          // scan failed: last good first
    CHECK(order[0] == 0);
}


static void test_note() {
    char b[64];
    const char* j = "{\"id\":\"n7\",\"text\":\"Hi Sid! \\\"Fish\\\" on\\nthe pier \\u00e9 \\ud83d\\udc1f\",\"from\":\"Rick\",\"t\":1797396720}";
    CHECK(hl_json_str(j, "id", b, sizeof(b)));
    CHECK_STR(b, "n7");
    CHECK(hl_json_str(j, "from", b, sizeof(b)));
    CHECK_STR(b, "Rick");
    CHECK(hl_json_str(j, "text", b, sizeof(b)));
    CHECK_STR(b, "Hi Sid! \"Fish\" on\nthe pier \xC3\xA9 \xF0\x9F\x90\x9F");
    CHECK(!hl_json_str(j, "t", b, sizeof(b)));                 // a number, not a string
    CHECK(!hl_json_str(j, "nope", b, sizeof(b)));
    char small[6];
    CHECK(hl_json_str("{\"text\":\"ab\xC3\xA9xyz\"}", "text", small, sizeof(small)));
    CHECK_STR(small, "ab\xC3\xA9x");                          // cut at a character boundary
    CHECK(hl_json_str("{\"a\":\"text\",\"text\": \"v\"}", "text", b, sizeof(b)));
    CHECK_STR(b, "v");                                        // "text" as a value is skipped
}

int main() {
    test_sun();
    test_moon();
    test_tides();
    test_openmeteo();
    test_misc();
    test_note();
    printf("%s (%d checks, %d failed)\n", failures ? "FAILED" : "OK", checks, failures);
    return failures ? 1 : 0;
}

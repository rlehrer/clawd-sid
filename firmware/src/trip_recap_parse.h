#pragma once
// Day Trail recap (contract v6, GET /buddy/recap) -> TripRecap, plus the pure
// helpers of the Recap page. Header-only and free of Arduino / LVGL, like
// trip_parse.h, so test/test_trip_recap runs the exact device code on the host.
// The board keeps ONE recap (the day on screen) in RAM and on LittleFS.

#include <ArduinoJson.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "trip_parse.h"      // TripBoundedAllocator, trip_copy_s / _posix, trip_as_epoch
#include "trip_logic.h"

#define TRIP_RECAP_STOPS     8
#define TRIP_RECAP_ROUTE     60
#define TRIP_RECAP_DAYS      31
#define TRIP_RECAP_HEAP      (12 * 1024)    // JSON heap cap for one recap
#define TRIP_RECAP_HOUR      21             // the relay builds the day's recap from 21:00 local,
#define TRIP_RECAP_MINUTE    20             // on a 15-min tick: the board's evening fetch is at 21:20

struct TripRecapStop {
    char    name[29];       // ASCII, <= 28 chars
    int64_t from, to;       // epochs
    uint8_t x, y;           // 0..255 in the route box (north up)
    bool    has_xy;
};

struct TripRecap {
    bool    valid;
    char    day[11];        // "2026-12-20" (Rick's local date)
    char    posix[48];
    int32_t steps;          // -1 = absent
    float   km;             // < 0 = absent
    char    city[21];
    bool    has_wx;
    int     wx_code;        // WMO
    int     wx_hi, wx_lo;   // °C (contract); the page converts when the status says "F"
    bool    has_hi, has_lo;
    uint8_t stop_n;
    TripRecapStop stops[TRIP_RECAP_STOPS];
    uint8_t route_n;
    uint8_t route[TRIP_RECAP_ROUTE][2];
    int32_t span_m;         // metres across the 0..255 box, 0 = absent
    int64_t at;
    uint8_t day_n;
    char    days[TRIP_RECAP_DAYS][11];   // oldest first
};

static inline bool trip_recap_day_ok(const char* s) {
    if (!s || strlen(s) != 10 || s[4] != '-' || s[7] != '-') return false;
    for (int i = 0; i < 10; i++)
        if (i != 4 && i != 7 && (s[i] < '0' || s[i] > '9')) return false;
    return true;
}

static inline uint8_t trip_recap_u8(JsonVariantConst v) {
    const int n = v.is<int>() ? v.as<int>() : 0;
    return (uint8_t)(n < 0 ? 0 : n > 255 ? 255 : n);
}

// Parse a recap document. `out` is rewritten only on success.
template <typename TInput>
bool trip_recap_parse(TInput&& in, TripRecap* out, char* err, size_t err_sz, size_t* peak = nullptr) {
    TripBoundedAllocator alloc(TRIP_RECAP_HEAP);
    JsonDocument doc(&alloc);
    const DeserializationError e = deserializeJson(doc, in, DeserializationOption::NestingLimit(6));
    if (peak) *peak = alloc.peak();
    if (e) { snprintf(err, err_sz, "json %s", e.c_str()); return false; }
    if (!doc["v"].is<int>() || doc["v"].as<int>() != 1) { snprintf(err, err_sz, "no v=1"); return false; }
    const char* day = doc["day"].is<const char*>() ? doc["day"].as<const char*>() : "";
    if (!trip_recap_day_ok(day)) { snprintf(err, err_sz, "bad day"); return false; }

    TripRecap* r = out;
    memset(r, 0, sizeof(*r));
    strlcpy(r->day, day, sizeof(r->day));
    trip_copy_posix(r->posix, sizeof(r->posix), doc["posix"]);
    r->steps = doc["steps"].is<long>() && doc["steps"].as<long>() >= 0 ? (int32_t)doc["steps"].as<long>() : -1;
    r->km = doc["km"].is<float>() && doc["km"].as<float>() >= 0 ? doc["km"].as<float>() : -1.0f;
    trip_copy_s(r->city, sizeof(r->city), doc["city"]);
    JsonObjectConst wx = doc["wx"];
    if (!wx.isNull() && wx["code"].is<int>()) {
        r->has_wx = true;
        r->wx_code = wx["code"].as<int>();
        r->has_hi = wx["hi"].is<int>();
        r->has_lo = wx["lo"].is<int>();
        r->wx_hi = r->has_hi ? wx["hi"].as<int>() : 0;
        r->wx_lo = r->has_lo ? wx["lo"].as<int>() : 0;
    }
    for (JsonObjectConst s : doc["stops"].as<JsonArrayConst>()) {
        if (r->stop_n >= TRIP_RECAP_STOPS) break;
        TripRecapStop& d = r->stops[r->stop_n];
        trip_copy_s(d.name, sizeof(d.name), s["name"]);
        d.from = trip_as_epoch(s["from"]);
        d.to = trip_as_epoch(s["to"]);
        JsonArrayConst xy = s["xy"];
        if (xy.size() == 2) { d.has_xy = true; d.x = trip_recap_u8(xy[0]); d.y = trip_recap_u8(xy[1]); }
        if (!d.name[0]) snprintf(d.name, sizeof(d.name), "Stop %u", (unsigned)r->stop_n + 1);
        r->stop_n++;
    }
    for (JsonArrayConst p : doc["route"].as<JsonArrayConst>()) {
        if (r->route_n >= TRIP_RECAP_ROUTE) break;
        if (p.size() != 2) continue;
        r->route[r->route_n][0] = trip_recap_u8(p[0]);
        r->route[r->route_n][1] = trip_recap_u8(p[1]);
        r->route_n++;
    }
    r->span_m = doc["span_m"].is<long>() && doc["span_m"].as<long>() > 0 ? (int32_t)doc["span_m"].as<long>() : 0;
    r->at = trip_as_epoch(doc["at"]);
    for (JsonVariantConst d : doc["days"].as<JsonArrayConst>()) {
        const char* s = d.is<const char*>() ? d.as<const char*>() : "";
        if (!trip_recap_day_ok(s)) continue;
        // keep the newest TRIP_RECAP_DAYS (the list is oldest first)
        if (r->day_n >= TRIP_RECAP_DAYS) {
            memmove(r->days[0], r->days[1], sizeof(r->days[0]) * (TRIP_RECAP_DAYS - 1));
            r->day_n--;
        }
        strlcpy(r->days[r->day_n++], s, sizeof(r->days[0]));
    }
    r->valid = true;
    return true;
}

// Index of `day` in days[], -1 if absent.
static inline int trip_recap_day_index(const TripRecap& r, const char* day) {
    for (int i = 0; i < r.day_n; i++)
        if (!strcmp(r.days[i], day)) return i;
    return -1;
}

// The day `dir` (+1 later, -1 earlier) away from the one shown, or false at
// either end. A shown day missing from days[] steps to the nearest by date.
static inline bool trip_recap_step_day(const TripRecap& r, int dir, char* out, size_t n) {
    if (!r.valid || r.day_n == 0) return false;
    const int i = trip_recap_day_index(r, r.day);
    int j = -1;
    if (i >= 0) {
        j = i + (dir > 0 ? 1 : -1);
    } else if (dir > 0) {                            // the first listed day after it
        for (int k = 0; k < r.day_n && j < 0; k++) if (strcmp(r.days[k], r.day) > 0) j = k;
    } else {
        for (int k = r.day_n - 1; k >= 0 && j < 0; k--) if (strcmp(r.days[k], r.day) < 0) j = k;
    }
    if (j < 0 || j >= r.day_n) return false;
    strlcpy(out, r.days[j], n);
    return true;
}

// Days from 1970-01-01 for a civil date (Howard Hinnant's algorithm).
static inline int64_t trip_days_from_civil(int y, int m, int d) {
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const int yoe = (int)(y - era * 400);
    const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + doe - 719468;
}

// "2026-12-20" -> "Sun Dec 20" (no time zones involved: it is a date).
static inline void trip_recap_day_label(const char* day, char* out, size_t n) {
    static const char* WD[] = {"Thu", "Fri", "Sat", "Sun", "Mon", "Tue", "Wed"};   // 1970-01-01 was a Thursday
    static const char* MO[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
    if (!trip_recap_day_ok(day)) { snprintf(out, n, "%s", day ? day : ""); return; }
    const int y = atoi(day), m = atoi(day + 5), d = atoi(day + 8);
    if (m < 1 || m > 12 || d < 1 || d > 31) { snprintf(out, n, "%s", day); return; }
    const int64_t z = trip_days_from_civil(y, m, d);
    snprintf(out, n, "%s %s %d", WD[((z % 7) + 7) % 7], MO[m - 1], d);
}

// The evening fetch: due once the Here clock has passed 21:20 since the last
// automatic fetch (`last_auto`, epoch; 0 = never). At most once per evening.
static inline bool trip_recap_evening_due(int64_t now, int64_t last_auto, const char* posix) {
    if (!trip_time_valid(now)) return false;
    // the most recent 21:20 at or before now
    const int64_t nine_pm = trip_next_hm(now - 86400 + 1, TRIP_RECAP_HOUR, TRIP_RECAP_MINUTE, posix);
    if (nine_pm <= 0 || nine_pm > now) return false;
    return last_auto < nine_pm;
}

// 0..255 route coordinate -> pixel in a box of `size` px with `inset` px of margin.
static inline int trip_recap_px(uint8_t v, int size, int inset) {
    return inset + ((int)v * (size - 1 - 2 * inset) + 127) / 255;
}

// "14,210"
static inline void trip_fmt_thousands(int32_t v, char* out, size_t n) {
    char t[16];
    snprintf(t, sizeof(t), "%ld", (long)(v < 0 ? -v : v));
    const int len = (int)strlen(t);
    size_t o = 0;
    if (v < 0 && o + 1 < n) out[o++] = '-';
    for (int i = 0; i < len && o + 1 < n; i++) {
        out[o++] = t[i];
        if ((len - 1 - i) % 3 == 0 && i != len - 1 && o + 1 < n) out[o++] = ',';
    }
    out[o] = '\0';
}

// "40m" / "1h 5m" for a stop's length.
static inline void trip_fmt_stay(int64_t secs, char* out, size_t n) {
    const int64_t m = (secs + 30) / 60;
    if (m < 60) snprintf(out, n, "%dm", (int)(m < 1 ? 1 : m));
    else if (m % 60) snprintf(out, n, "%dh %dm", (int)(m / 60), (int)(m % 60));
    else snprintf(out, n, "%dh", (int)(m / 60));
}

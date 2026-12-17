#pragma once
// Home edition ("Sid edition") pure helpers: no Arduino / LVGL, host-tested in
// test/test_home_logic.
//
//   * sun: first light (civil dawn), sunrise, sunset, last light
//   * moon: phase name + illuminated fraction, rise / set / transits
//   * solunar periods: majors = moon overhead / underfoot +-1 h,
//     minors = moonrise / moonset +-30 min (the usual solunar tables)
//   * NOAA CO-OPS tide predictions: a streaming parser for the datagetter JSON
//     (hilo and hourly), the next high / low, the level at any time
//   * Open-Meteo: number extraction from the small forecast / marine JSON
//   * URLs for both APIs, compass words, saved-network try order
//
// Astronomy follows Paul Schlyter's "How to compute planetary positions"
// (sun ~1', moon ~2' with the main perturbations), plenty for rise / set /
// transit times to a minute or two. Times are UTC epoch seconds.

#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

#ifndef HL_PI
#define HL_PI 3.14159265358979323846
#endif
#define HL_RAD (HL_PI / 180.0)
#define HL_DEG (180.0 / HL_PI)

static inline double hl_rev(double x) { x = fmod(x, 360.0); return x < 0 ? x + 360.0 : x; }
static inline double hl_rev180(double x) { x = hl_rev(x); return x > 180.0 ? x - 360.0 : x; }

// Schlyter's day number: days since 2000 Jan 0.0 UT.
static inline double hl_dnum(int64_t t) { return (double)(t - 946598400LL) / 86400.0; }

struct HlEq { double ra, dec, lon_ecl, lat_ecl, r; };   // degrees; r: AU (sun) or Earth radii (moon)

static inline double hl_ecl(double d) { return 23.4393 - 3.563e-7 * d; }

static inline void hl_eq_from_ecl(double lon, double lat, double r, double d, HlEq* o) {
    const double xg = r * cos(lon * HL_RAD) * cos(lat * HL_RAD);
    const double yg = r * sin(lon * HL_RAD) * cos(lat * HL_RAD);
    const double zg = r * sin(lat * HL_RAD);
    const double e = hl_ecl(d) * HL_RAD;
    const double xe = xg, ye = yg * cos(e) - zg * sin(e), ze = yg * sin(e) + zg * cos(e);
    o->ra = hl_rev(atan2(ye, xe) * HL_DEG);
    o->dec = atan2(ze, sqrt(xe * xe + ye * ye)) * HL_DEG;
    o->lon_ecl = hl_rev(lon);
    o->lat_ecl = lat;
    o->r = r;
}

static inline void hl_sun(int64_t t, HlEq* o) {
    const double d = hl_dnum(t);
    const double w = 282.9404 + 4.70935e-5 * d;
    const double e = 0.016709 - 1.151e-9 * d;
    const double M = hl_rev(356.0470 + 0.9856002585 * d);
    const double E = M + e * HL_DEG * sin(M * HL_RAD) * (1.0 + e * cos(M * HL_RAD));
    const double xv = cos(E * HL_RAD) - e, yv = sqrt(1.0 - e * e) * sin(E * HL_RAD);
    const double v = atan2(yv, xv) * HL_DEG, r = sqrt(xv * xv + yv * yv);
    hl_eq_from_ecl(v + w, 0.0, r, d, o);
}

static inline void hl_moon(int64_t t, HlEq* o) {
    const double d = hl_dnum(t);
    const double N = hl_rev(125.1228 - 0.0529538083 * d);
    const double i = 5.1454;
    const double w = hl_rev(318.0634 + 0.1643573223 * d);
    const double a = 60.2666, e = 0.054900;
    const double M = hl_rev(115.3654 + 13.0649929509 * d);
    double E = M + e * HL_DEG * sin(M * HL_RAD) * (1.0 + e * cos(M * HL_RAD));
    for (int k = 0; k < 5; k++)
        E = E - (E - e * HL_DEG * sin(E * HL_RAD) - M) / (1.0 - e * cos(E * HL_RAD));
    const double xv = a * (cos(E * HL_RAD) - e), yv = a * sqrt(1.0 - e * e) * sin(E * HL_RAD);
    const double v = atan2(yv, xv) * HL_DEG;
    double r = sqrt(xv * xv + yv * yv);
    const double vw = (v + w) * HL_RAD, Nr = N * HL_RAD, ir = i * HL_RAD;
    const double xh = r * (cos(Nr) * cos(vw) - sin(Nr) * sin(vw) * cos(ir));
    const double yh = r * (sin(Nr) * cos(vw) + cos(Nr) * sin(vw) * cos(ir));
    const double zh = r * (sin(vw) * sin(ir));
    double lon = atan2(yh, xh) * HL_DEG;
    double lat = atan2(zh, sqrt(xh * xh + yh * yh)) * HL_DEG;
    // Perturbations
    const double Ms = hl_rev(356.0470 + 0.9856002585 * d);
    const double ws = 282.9404 + 4.70935e-5 * d;
    const double Ls = Ms + ws, Lm = M + w + N;
    const double D = Lm - Ls, F = Lm - N, Mm = M;
#define S_(x) sin((x) * HL_RAD)
#define C_(x) cos((x) * HL_RAD)
    lon += -1.274 * S_(Mm - 2 * D) + 0.658 * S_(2 * D) - 0.186 * S_(Ms) - 0.059 * S_(2 * Mm - 2 * D)
           - 0.057 * S_(Mm - 2 * D + Ms) + 0.053 * S_(Mm + 2 * D) + 0.046 * S_(2 * D - Ms) + 0.041 * S_(Mm - Ms)
           - 0.035 * S_(D) - 0.031 * S_(Mm + Ms) - 0.015 * S_(2 * F - 2 * D) + 0.011 * S_(Mm - 4 * D);
    lat += -0.173 * S_(F - 2 * D) - 0.055 * S_(Mm - F - 2 * D) - 0.046 * S_(Mm + F - 2 * D) + 0.033 * S_(F + 2 * D)
           + 0.017 * S_(2 * Mm + F);
    r += -0.58 * C_(Mm - 2 * D) - 0.46 * C_(2 * D);
#undef S_
#undef C_
    hl_eq_from_ecl(lon, lat, r, d, o);
}

// Local hour angle (degrees, -180..180) of a body at RA `ra` seen from east longitude `lon`.
static inline double hl_hour_angle(int64_t t, double lon, double ra) {
    const double jd = (double)t / 86400.0 + 2440587.5;
    const double gmst = 280.46061837 + 360.98564736629 * (jd - 2451545.0);
    return hl_rev180(gmst + lon - ra);
}

static inline double hl_alt(double lat, double dec, double ha) {
    const double s = sin(lat * HL_RAD) * sin(dec * HL_RAD) + cos(lat * HL_RAD) * cos(dec * HL_RAD) * cos(ha * HL_RAD);
    return asin(s < -1 ? -1 : s > 1 ? 1 : s) * HL_DEG;
}

// What a crossing search looks at.
enum { HL_F_SUN_ALT = 0, HL_F_MOON_ALT, HL_F_MOON_HA, HL_F_MOON_HA_LOWER };

static inline double hl_f(int what, int64_t t, double lat, double lon, double h0) {
    HlEq q;
    if (what == HL_F_SUN_ALT) {
        hl_sun(t, &q);
        return hl_alt(lat, q.dec, hl_hour_angle(t, lon, q.ra)) - h0;
    }
    hl_moon(t, &q);
    const double ha = hl_hour_angle(t, lon, q.ra);
    if (what == HL_F_MOON_HA) return ha;                       // 0 = upper transit (overhead)
    if (what == HL_F_MOON_HA_LOWER) return hl_rev180(ha + 180.0);   // 0 = lower transit (underfoot)
    // Moon: geocentric altitude against the standard rise altitude
    // 0.7275 * parallax - 0.5667 (about +0.13 deg).
    const double par = asin(1.0 / q.r) * HL_DEG;
    return hl_alt(lat, q.dec, ha) - (0.7275 * par - 0.5667);
}

// Crossings of zero in [t0, t1): rising (f goes - to +) and/or falling.
// Writes up to `max` times into out[], *dir_out[k] = +1 rising, -1 falling.
// Hour-angle functions jump by 360 at +-180; those jumps are not crossings.
static inline int hl_crossings(int what, int64_t t0, int64_t t1, double lat, double lon, double h0,
                               int64_t* out, int* dir_out, int max) {
    const int step = 600;
    int n = 0;
    double fa = hl_f(what, t0, lat, lon, h0);
    for (int64_t a = t0; a < t1 && n < max; a += step) {
        const int64_t b = a + step;
        const double fb = hl_f(what, b, lat, lon, h0);
        const bool angle = what == HL_F_MOON_HA || what == HL_F_MOON_HA_LOWER;
        if ((fa < 0) != (fb < 0) && !(angle && (fabs(fa) > 90 || fabs(fb) > 90))) {
            int64_t lo = a, hi = b;
            double flo = fa;
            while (hi - lo > 10) {
                const int64_t mid = lo + (hi - lo) / 2;
                const double fm = hl_f(what, mid, lat, lon, h0);
                if ((fm < 0) == (flo < 0)) { lo = mid; flo = fm; } else hi = mid;
            }
            const int64_t tc = lo + (hi - lo) / 2;
            if (tc >= t0 && tc < t1) {
                out[n] = tc;
                if (dir_out) dir_out[n] = fa < 0 ? +1 : -1;
                n++;
            }
        }
        fa = fb;
    }
    return n;
}

// The sun on the local day [day0, day0 + 86400): 0 = none (polar day / night).
struct HlSunDay { int64_t first_light, rise, set, last_light; };

static inline void hl_sun_day(int64_t day0, double lat, double lon, HlSunDay* o) {
    memset(o, 0, sizeof(*o));
    int64_t t[4];
    int dir[4];
    int n = hl_crossings(HL_F_SUN_ALT, day0, day0 + 86400, lat, lon, -0.833, t, dir, 4);
    for (int k = 0; k < n; k++) { if (dir[k] > 0 && !o->rise) o->rise = t[k]; if (dir[k] < 0 && !o->set) o->set = t[k]; }
    n = hl_crossings(HL_F_SUN_ALT, day0, day0 + 86400, lat, lon, -6.0, t, dir, 4);
    for (int k = 0; k < n; k++) {
        if (dir[k] > 0 && !o->first_light) o->first_light = t[k];
        if (dir[k] < 0 && !o->last_light) o->last_light = t[k];
    }
}

// Moon phase from the sun-moon elongation.
struct HlMoonPhase {
    double illum;      // 0..1 lit fraction
    double age_deg;    // moon minus sun ecliptic longitude, 0..360 (0 new, 180 full)
    const char* name;
};

static inline const char* hl_phase_name(double a) {
    if (a < 7 || a >= 353) return "New moon";
    if (a < 83)  return "Waxing crescent";
    if (a < 97)  return "First quarter";
    if (a < 173) return "Waxing gibbous";
    if (a < 187) return "Full moon";
    if (a < 263) return "Waning gibbous";
    if (a < 277) return "Last quarter";
    return "Waning crescent";
}

static inline void hl_moon_phase(int64_t t, HlMoonPhase* o) {
    HlEq s, m;
    hl_sun(t, &s);
    hl_moon(t, &m);
    const double el = acos(cos(m.lat_ecl * HL_RAD) * cos((m.lon_ecl - s.lon_ecl) * HL_RAD));
    // Phase angle from the elongation (Earth-moon distance vs the sun's).
    const double R = s.r * 23455.0;   // AU in Earth radii
    const double i = atan2(R * sin(el), m.r - R * cos(el));
    o->illum = (1.0 + cos(i)) / 2.0;
    o->age_deg = hl_rev(m.lon_ecl - s.lon_ecl);
    o->name = hl_phase_name(o->age_deg);
}

// Solunar periods for the local day [day0, day0 + 86400).
#define HL_SOL_MAX 6
struct HlPeriod { int64_t from, to; uint8_t major; };
struct HlSolunar {
    int n;
    HlPeriod p[HL_SOL_MAX];               // sorted by start
    int64_t moonrise, moonset;            // 0 = none that day
    int64_t transit;                      // upper transit (overhead), 0 = none
};

static inline void hl_solunar(int64_t day0, double lat, double lon, HlSolunar* o) {
    memset(o, 0, sizeof(*o));
    int64_t t[4];
    int dir[4];
    int n;
    n = hl_crossings(HL_F_MOON_HA, day0, day0 + 86400, lat, lon, 0, t, dir, 2);
    for (int k = 0; k < n && o->n < HL_SOL_MAX; k++) {
        if (dir[k] < 0) continue;                         // HA goes - to + through transit
        if (!o->transit) o->transit = t[k];
        o->p[o->n++] = HlPeriod{t[k] - 3600, t[k] + 3600, 1};
    }
    n = hl_crossings(HL_F_MOON_HA_LOWER, day0, day0 + 86400, lat, lon, 0, t, dir, 2);
    for (int k = 0; k < n && o->n < HL_SOL_MAX; k++) {
        if (dir[k] < 0) continue;
        o->p[o->n++] = HlPeriod{t[k] - 3600, t[k] + 3600, 1};
    }
    n = hl_crossings(HL_F_MOON_ALT, day0, day0 + 86400, lat, lon, 0, t, dir, 4);
    for (int k = 0; k < n; k++) {
        if (dir[k] > 0 && !o->moonrise) o->moonrise = t[k];
        if (dir[k] < 0 && !o->moonset) o->moonset = t[k];
        if (o->n < HL_SOL_MAX) o->p[o->n++] = HlPeriod{t[k] - 1800, t[k] + 1800, 0};
    }
    for (int a = 1; a < o->n; a++)                      // insertion sort by start
        for (int b = a; b > 0 && o->p[b].from < o->p[b - 1].from; b--) {
            const HlPeriod x = o->p[b]; o->p[b] = o->p[b - 1]; o->p[b - 1] = x;
        }
}

// ---------------------------------------------------------------------------
// Time
// ---------------------------------------------------------------------------

// Days since 1970-01-01 for a civil date (Howard Hinnant's algorithm).
static inline int64_t hl_days_from_civil(int y, int m, int d) {
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (int64_t)era * 146097 + (int64_t)doe - 719468;
}

// "2026-12-16 04:52" (UTC) -> epoch; -1 if malformed.
static inline int64_t hl_parse_noaa_time(const char* s) {
    int y, mo, d, h, mi;
    if (sscanf(s, "%4d-%2d-%2d %2d:%2d", &y, &mo, &d, &h, &mi) != 5) return -1;
    if (y < 2000 || mo < 1 || mo > 12 || d < 1 || d > 31 || h > 23 || mi > 59) return -1;
    return hl_days_from_civil(y, mo, d) * 86400 + h * 3600 + mi * 60;
}

static inline void hl_ymd(int64_t t, int* y, int* m, int* d) {
    int64_t z = (t >= 0 ? t : t - 86399) / 86400 + 719468;
    const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
    const unsigned doe = (unsigned)(z - era * 146097);
    const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
    const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
    const unsigned mp = (5 * doy + 2) / 153;
    *d = (int)(doy - (153 * mp + 2) / 5 + 1);
    *m = (int)(mp < 10 ? mp + 3 : mp - 9);
    *y = (int)(yoe + era * 400 + (*m <= 2));
}

// ---------------------------------------------------------------------------
// Tides (NOAA CO-OPS datagetter, units=english, time_zone=gmt)
// ---------------------------------------------------------------------------

#define HL_HILO_MAX   40      // ~8 days of highs and lows (4 a day here)
#define HL_HOURLY_MAX 200     // 8 days + a bit, one level per hour

struct HlTideEvt { int64_t t; float ft; char type; };   // type 'H' / 'L'

// Streaming parser: feed bytes as they arrive; records are delivered through
// the callback. Understands {"predictions":[{"t":"..","v":"..","type":"H"},..]}
// and notices {"error":{...}}.
typedef void (*HlNoaaRec)(void* ctx, int64_t t, float v, char type);
struct HlNoaaParser {
    char buf[32];
    uint8_t blen;
    bool in_str, esc, after_colon;
    char key[12];
    int64_t t;
    float v;
    bool has_t, has_v;
    char type;
    bool error;
    int records;
    HlNoaaRec cb;
    void* ctx;
};

static inline void hl_noaa_init(HlNoaaParser* p, HlNoaaRec cb, void* ctx) {
    memset(p, 0, sizeof(*p));
    p->cb = cb;
    p->ctx = ctx;
}

static inline void hl_noaa_feed(HlNoaaParser* p, const char* data, size_t n) {
    for (size_t i = 0; i < n; i++) {
        const char c = data[i];
        if (p->in_str) {
            if (p->esc) { p->esc = false; continue; }
            if (c == '\\') { p->esc = true; continue; }
            if (c != '"') {
                if (p->blen + 1 < sizeof(p->buf)) p->buf[p->blen++] = c;
                continue;
            }
            p->in_str = false;
            p->buf[p->blen] = '\0';
            if (!p->after_colon) {                   // a key
                strncpy(p->key, p->buf, sizeof(p->key) - 1);
                p->key[sizeof(p->key) - 1] = '\0';
                if (!strcmp(p->key, "error")) p->error = true;
            } else {                                 // a string value
                if (!strcmp(p->key, "t")) { p->t = hl_parse_noaa_time(p->buf); p->has_t = p->t > 0; }
                else if (!strcmp(p->key, "v")) { char* e; p->v = strtof(p->buf, &e); p->has_v = e != p->buf; }
                else if (!strcmp(p->key, "type")) p->type = p->buf[0];
                p->after_colon = false;
            }
            continue;
        }
        switch (c) {
        case '"': p->in_str = true; p->blen = 0; break;
        case ':': p->after_colon = true; break;
        case ',': p->after_colon = false; break;
        case '{': p->has_t = p->has_v = false; p->type = 0; p->after_colon = false; break;
        case '}':
            if (p->has_t && p->has_v) {
                p->records++;
                if (p->cb) p->cb(p->ctx, p->t, p->v, p->type);
            }
            p->has_t = p->has_v = false;
            p->type = 0;
            p->after_colon = false;
            break;
        default: break;                              // numbers / null: no field we use is unquoted
        }
    }
}

// The cached tide predictions (also the on-flash format, see home_net.cpp).
#define HL_TIDE_MAGIC 0x54494433u   // "TID3"
struct HlTides {
    uint32_t magic;
    char     station[12];
    int64_t  fetched_at;            // epoch of the fetch (0 = never)
    int64_t  hourly_t0;             // time of hourly[0]
    uint16_t n_hilo, n_hourly;
    HlTideEvt hilo[HL_HILO_MAX];
    int16_t  hourly[HL_HOURLY_MAX];  // hundredths of a foot
};

// Index of the first high/low after `now`, -1 if none cached.
static inline int hl_tide_next(const HlTides* td, int64_t now) {
    for (int i = 0; i < td->n_hilo; i++) if (td->hilo[i].t > now) return i;
    return -1;
}

// Last time the cache covers (hilo or hourly), 0 if empty.
static inline int64_t hl_tide_until(const HlTides* td) {
    int64_t u = td->n_hilo ? td->hilo[td->n_hilo - 1].t : 0;
    const int64_t h = td->n_hourly ? td->hourly_t0 + (int64_t)(td->n_hourly - 1) * 3600 : 0;
    return h > u ? h : u;
}

// Water level (ft) at t: the hourly predictions (linear between hours) where
// they reach, else a cosine between the surrounding high and low (the usual
// "rule of twelfths" shape). False if t is outside what is cached.
static inline bool hl_tide_level(const HlTides* td, int64_t t, float* ft) {
    if (td->n_hourly >= 2 && t >= td->hourly_t0) {
        const int64_t dt = t - td->hourly_t0;
        const int k = (int)(dt / 3600);
        if (k + 1 < td->n_hourly) {
            const float f = (float)(dt - (int64_t)k * 3600) / 3600.0f;
            *ft = (td->hourly[k] + (td->hourly[k + 1] - td->hourly[k]) * f) / 100.0f;
            return true;
        }
        if (k + 1 == td->n_hourly && dt == (int64_t)k * 3600) { *ft = td->hourly[k] / 100.0f; return true; }
    }
    for (int i = 0; i + 1 < td->n_hilo; i++) {
        const HlTideEvt& a = td->hilo[i];
        const HlTideEvt& b = td->hilo[i + 1];
        if (t < a.t || t > b.t || b.t <= a.t) continue;
        const double x = (double)(t - a.t) / (double)(b.t - a.t);
        *ft = (float)(a.ft + (b.ft - a.ft) * (1.0 - cos(HL_PI * x)) / 2.0);
        return true;
    }
    return false;
}

// ---------------------------------------------------------------------------
// Open-Meteo: numbers out of the small JSON bodies
// ---------------------------------------------------------------------------

// The value of "key" inside the object "section" ("current", "daily"); for an
// array value, element idx. Returns false when absent or null.
static inline bool hl_json_num(const char* json, const char* section, const char* key, int idx, double* out) {
    char pat[48];
    snprintf(pat, sizeof(pat), "\"%s\":{", section);
    const char* s = strstr(json, pat);
    if (!s) return false;
    s += strlen(pat);
    // End of the section: the matching brace (the sections hold no nested objects).
    const char* end = strchr(s, '}');
    if (!end) return false;
    snprintf(pat, sizeof(pat), "\"%s\":", key);
    const char* k = s;
    for (;;) {
        k = strstr(k, pat);
        if (!k || k > end) return false;
        if (k[-1] == '{' || k[-1] == ',') break;          // a key, not the tail of a longer one
        k += 1;
    }
    const char* v = k + strlen(pat);
    if (*v == '[') {
        v++;
        for (int i = 0; i < idx; i++) {
            v = strchr(v, ',');
            if (!v || v > end) return false;
            v++;
        }
    } else if (idx != 0) {
        return false;
    }
    if (!strncmp(v, "null", 4)) return false;
    char* e;
    const double d = strtod(v, &e);
    if (e == v) return false;
    *out = d;
    return true;
}

// A top-level string value ("Rick says hi" note: {"id","text","from","t"}).
// Decodes \" \\ \/ \n \t \uXXXX (to UTF-8, surrogate pairs too); \n becomes a
// newline. Truncates to n-1 bytes at a UTF-8 boundary. False when absent / not
// a string.
static inline bool hl_json_str(const char* json, const char* key, char* out, size_t n) {
    if (!n) return false;
    out[0] = '\0';
    char pat[40];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char* k = json;
    const char* v = nullptr;
    while ((k = strstr(k, pat)) != nullptr) {
        const char* p = k + strlen(pat);
        while (*p == ' ') p++;
        if (*p == ':') { p++; while (*p == ' ') p++; if (*p == '"') { v = p + 1; break; } return false; }
        k = p;                                   // that was a value, not a key
    }
    if (!v) return false;
    size_t o = 0;
    auto put = [&](uint32_t c) {
        char b[4]; size_t m;
        if (c < 0x80) { b[0] = (char)c; m = 1; }
        else if (c < 0x800) { b[0] = (char)(0xC0 | (c >> 6)); b[1] = (char)(0x80 | (c & 0x3F)); m = 2; }
        else if (c < 0x10000) { b[0] = (char)(0xE0 | (c >> 12)); b[1] = (char)(0x80 | ((c >> 6) & 0x3F)); b[2] = (char)(0x80 | (c & 0x3F)); m = 3; }
        else { b[0] = (char)(0xF0 | (c >> 18)); b[1] = (char)(0x80 | ((c >> 12) & 0x3F)); b[2] = (char)(0x80 | ((c >> 6) & 0x3F)); b[3] = (char)(0x80 | (c & 0x3F)); m = 4; }
        if (o + m >= n) return false;
        memcpy(out + o, b, m); o += m; out[o] = '\0';
        return true;
    };
    auto hex4 = [](const char* h, uint32_t* c) {
        uint32_t x = 0;
        for (int i = 0; i < 4; i++) {
            const char ch = h[i];
            x <<= 4;
            if (ch >= '0' && ch <= '9') x |= (uint32_t)(ch - '0');
            else if (ch >= 'a' && ch <= 'f') x |= (uint32_t)(ch - 'a' + 10);
            else if (ch >= 'A' && ch <= 'F') x |= (uint32_t)(ch - 'A' + 10);
            else return false;
        }
        *c = x;
        return true;
    };
    for (const char* p = v; *p; p++) {
        if (*p == '"') return true;
        uint32_t c = (uint8_t)*p;
        if (c == '\\') {
            p++;
            switch (*p) {
            case 'n': c = '\n'; break;
            case 't': c = ' '; break;
            case 'r': continue;
            case 'b': case 'f': continue;
            case 'u': {
                if (!hex4(p + 1, &c)) return false;
                p += 4;
                if (c >= 0xD800 && c < 0xDC00 && p[1] == '\\' && p[2] == 'u') {
                    uint32_t lo;
                    if (hex4(p + 3, &lo) && lo >= 0xDC00 && lo < 0xE000) { c = 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00); p += 6; }
                }
                break;
            }
            case '\0': return false;
            default: c = (uint8_t)*p; break;            // \" \\ \/
            }
            if (!put(c)) return true;                    // full: keep what fits
        } else {
            // Raw UTF-8: copy the whole sequence or stop.
            size_t m = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : 4;
            if (o + m >= n) return true;
            for (size_t i = 0; i < m && p[i]; i++) out[o++] = p[i];
            out[o] = '\0';
            p += m - 1;
        }
    }
    return false;                                        // unterminated
}

// ---------------------------------------------------------------------------
// URLs
// ---------------------------------------------------------------------------

// Open-Meteo has plain-HTTP endpoints, so weather costs no TLS session.
static inline int hl_url_weather(char* b, size_t n, double lat, double lon) {
    return snprintf(b, n,
        "http://api.open-meteo.com/v1/forecast?latitude=%.4f&longitude=%.4f"
        "&current=temperature_2m,weather_code,wind_speed_10m,wind_direction_10m,wind_gusts_10m,is_day"
        "&daily=temperature_2m_max,temperature_2m_min,weather_code"
        "&temperature_unit=fahrenheit&wind_speed_unit=mph&timezone=GMT&forecast_days=1&timeformat=unixtime",
        lat, lon);
}

static inline int hl_url_marine(char* b, size_t n, double lat, double lon) {
    return snprintf(b, n,
        "http://marine-api.open-meteo.com/v1/marine?latitude=%.4f&longitude=%.4f"
        "&current=wave_height,wave_period,wave_direction,swell_wave_height,swell_wave_period,sea_surface_temperature"
        "&length_unit=imperial&temperature_unit=fahrenheit&timezone=GMT&timeformat=unixtime",
        lat, lon);
}

// interval: "hilo" or "h". begin = the UTC day YYYYMMDD, hours from there.
static inline int hl_url_noaa_tides(char* b, size_t n, const char* station, int y, int m, int d, int hours,
                                    const char* interval) {
    return snprintf(b, n,
        "https://api.tidesandcurrents.noaa.gov/api/prod/datagetter?product=predictions&application=clawd_home"
        "&begin_date=%04d%02d%02d&range=%d&datum=MLLW&station=%s&time_zone=gmt&units=english&interval=%s&format=json",
        y, m, d, hours, station, interval);
}

static inline int hl_url_noaa_latest(char* b, size_t n, const char* station, const char* product) {
    return snprintf(b, n,
        "https://api.tidesandcurrents.noaa.gov/api/prod/datagetter?product=%s&application=clawd_home"
        "&date=latest&station=%s&time_zone=gmt&units=english&format=json",
        product, station);
}

// A NOAA station id: digits only, 7 of them.
static inline bool hl_station_ok(const char* s) {
    if (!s || strlen(s) != 7) return false;
    for (const char* p = s; *p; p++) if (*p < '0' || *p > '9') return false;
    return true;
}

// ---------------------------------------------------------------------------
// Small words
// ---------------------------------------------------------------------------

static inline const char* hl_compass(double deg) {
    static const char* const P[16] = {"N", "NNE", "NE", "ENE", "E", "ESE", "SE", "SSE",
                                      "S", "SSW", "SW", "WSW", "W", "WNW", "NW", "NNW"};
    return P[(int)floor(hl_rev(deg) / 22.5 + 0.5) % 16];
}

// "WIFI:T:nopass;S:<ssid>;;" with \ ; , : " escaped (what the iPhone camera reads).
static inline void hl_wifi_qr(const char* ssid, char* out, size_t n) {
    size_t o = 0;
    const char* head = "WIFI:T:nopass;S:";
    for (const char* p = head; *p && o + 1 < n; p++) out[o++] = *p;
    for (const char* p = ssid; *p && o + 2 < n; p++) {
        if (strchr("\\;,:\"", *p)) out[o++] = '\\';
        out[o++] = *p;
    }
    for (const char* p = ";;"; *p && o + 1 < n; p++) out[o++] = *p;
    out[o] = '\0';
}

// Try order for saved networks: the ones heard in the last scan first (the
// last one that worked ahead of the rest, then by signal), then the ones not
// heard (a hidden SSID never shows up in a scan, but may still connect).
// saved[i] = SSID, n saved; heard[] / rssi[] = the scan (nh entries).
// order[] gets indices into saved; returns n.
static inline int hl_try_order(const char* const* saved, int n, int last_good, const char* const* heard,
                               const int* rssi, int nh, int* order) {
    int best_rssi[8];
    for (int i = 0; i < n && i < 8; i++) {
        best_rssi[i] = -1000;
        for (int k = 0; k < nh; k++)
            if (!strcmp(saved[i], heard[k]) && rssi[k] > best_rssi[i]) best_rssi[i] = rssi[k];
    }
    int m = 0;
    for (int i = 0; i < n && i < 8; i++) order[m++] = i;
    // Sort: heard before not heard; among heard, last_good first, then RSSI.
    for (int a = 1; a < m; a++)
        for (int b = a; b > 0; b--) {
            const int x = order[b], y = order[b - 1];
            const bool hx = best_rssi[x] > -1000, hy = best_rssi[y] > -1000;
            bool before;
            if (hx != hy) before = hx;
            else if (x == last_good || y == last_good) before = x == last_good;
            else before = hx && best_rssi[x] > best_rssi[y];
            if (!before) break;
            order[b] = y; order[b - 1] = x;
        }
    return m;
}

// POSIX TZ strings the setup page offers.
struct HlZone { const char* name; const char* posix; };
static const HlZone HL_ZONES[] = {
    {"Pacific", "PST8PDT,M3.2.0,M11.1.0"},
    {"Mountain", "MST7MDT,M3.2.0,M11.1.0"},
    {"Arizona", "MST7"},
    {"Central", "CST6CDT,M3.2.0,M11.1.0"},
    {"Eastern", "EST5EDT,M3.2.0,M11.1.0"},
    {"Alaska", "AKST9AKDT,M3.2.0,M11.1.0"},
    {"Hawaii", "HST10"},
};
#define HL_ZONES_N ((int)(sizeof(HL_ZONES) / sizeof(HL_ZONES[0])))

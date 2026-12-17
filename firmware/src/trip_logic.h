#pragma once
// Trip Buddy — pure helpers with no Arduino / LVGL / hardware dependencies, so
// the host unit test (test/test_trip_logic) can exercise them with plain g++.
// Everything here is header-only and allocation-free.

#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <strings.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <math.h>

// Earliest wall-clock time we believe (2025-01-01T00:00:00Z). Anything before
// is a clock that was never set (cold boot without RTC/network).
#define TRIP_TIME_VALID_AFTER 1735689600LL

// An alarm whose time passed while the board was off or busy still rings if
// we notice within this window; older ones are considered missed.
#define TRIP_ALARM_LATE_WINDOW_S (30 * 60)

// An unset RTC can come up with garbage far in the future (seen: year 2056),
// so anything past 2035 is treated as invalid too.
#define TRIP_TIME_VALID_BEFORE 2051222400LL  /* 2035-01-01 UTC */
static inline bool trip_time_valid(int64_t now) { return now >= TRIP_TIME_VALID_AFTER && now < TRIP_TIME_VALID_BEFORE; }

static inline bool trip_alarm_due(int64_t now, int64_t at) {
    return trip_time_valid(now) && at > 0 && now >= at && now - at < TRIP_ALARM_LATE_WINDOW_S;
}

// ---- Alarms set on the board (wall-clock time in the Here zone) ----
// The first time it is hour:minute local in `posix` at or after `from` (UTC
// epoch). mktime with tm_isdst = -1 picks the right offset on each day, so a
// daily alarm stays at 6:30 local across DST changes. A time that doesn't
// exist (inside a spring-forward gap) comes out shifted by the gap, which is
// what a phone does too. Switches the process TZ (as trip_localtime does).
static inline int64_t trip_next_hm(int64_t from, int hour, int minute, const char* posix) {
    setenv("TZ", (posix && *posix) ? posix : "UTC0", 1);
    tzset();
    const time_t f = (time_t)from;
    struct tm base;
    localtime_r(&f, &base);
    for (int d = -1; d <= 2; d++) {
        struct tm c = base;
        c.tm_mday += d;
        c.tm_hour = hour;
        c.tm_min = minute;
        c.tm_sec = 0;
        c.tm_isdst = -1;
        const time_t t = mktime(&c);
        if (t != (time_t)-1 && (int64_t)t >= from) return (int64_t)t;
    }
    return 0;
}

// The occurrence of a board alarm that should ring now, or 0: the latest
// hour:minute (Here zone) within the late window that is newer than `last`.
// Follows Rick across time zones: after a flight 6:30 means 6:30 where he is.
static inline int64_t trip_local_alarm_due(int64_t now, int hour, int minute, int64_t last, const char* posix) {
    if (!trip_time_valid(now)) return 0;
    const int64_t occ = trip_next_hm(now - TRIP_ALARM_LATE_WINDOW_S + 1, hour, minute, posix);
    return (occ > 0 && occ <= now && occ > last) ? occ : 0;
}

// When a board alarm rings next (for "next alarm 6:30 AM"), 0 if never.
static inline int64_t trip_local_alarm_next(int64_t now, int hour, int minute, int64_t last, const char* posix) {
    const int64_t from = (last >= now ? last : now) + 1;
    return trip_next_hm(from, hour, minute, posix);
}

// ---- The Clawd alarm: one time, then it clears itself ----
// It rings at the first hour:minute (Here zone) after the moment it was set
// (`set_at`), like a one-off board alarm, so 6:30 set at 23:00 means tomorrow
// and set at 6:00 means in half an hour.
static inline int64_t trip_once_alarm_at(int64_t set_at, int hour, int minute, const char* posix) {
    if (!trip_time_valid(set_at)) return 0;
    return trip_next_hm(set_at + 1, hour, minute, posix);
}

// 1 = ring now (*occ = the time it was for), 0 = not yet (or no clock),
// -1 = missed by more than the late window (the board was off): clear it.
static inline int trip_once_alarm_check(int64_t now, int hour, int minute, int64_t set_at, const char* posix,
                                        int64_t* occ) {
    if (!trip_time_valid(now)) return 0;
    const int64_t at = trip_once_alarm_at(set_at, hour, minute, posix);
    if (at <= 0 || now < at) return 0;
    if (occ) *occ = at;
    return now - at < TRIP_ALARM_LATE_WINDOW_S ? 1 : -1;
}

// The alarm page's countdown: "6h 12m", "6h", "12m", "42s" (last minute), "now".
// `delta` = ring time - now, seconds. Minutes round up, as in "in 12m".
static inline void trip_fmt_wake(int64_t delta, char* buf, size_t n) {
    if (n == 0) return;
    if (delta <= 0)  { snprintf(buf, n, "now"); return; }
    if (delta < 60)  { snprintf(buf, n, "%ds", (int)delta); return; }
    const int64_t mins = (delta + 59) / 60;
    if (mins < 60) { snprintf(buf, n, "%dm", (int)mins); return; }
    const int h = (int)(mins / 60), m = (int)(mins % 60);
    if (m) snprintf(buf, n, "%dh %dm", h, m);
    else   snprintf(buf, n, "%dh", h);
}

// Contract units are °C; the device converts for display when units == "F".
static inline int trip_c_to_f(float c) { return (int)lroundf(c * 9.0f / 5.0f + 32.0f); }

// "in 3h 20m" / "in 12m" / "in 2d 4h" / "now". `delta` = at - now, seconds.
// Past items (delta < -60) give "" — the caller decides what to show instead.
static inline void trip_fmt_countdown(int64_t delta, char* buf, size_t n) {
    if (n == 0) return;
    if (delta < -60) { buf[0] = '\0'; return; }
    if (delta < 60)  { snprintf(buf, n, "now"); return; }
    const int64_t mins = (delta + 59) / 60;          // round up: "in 1m" until it's due
    if (mins < 60)        snprintf(buf, n, "in %dm", (int)mins);
    else if (mins < 1440) {
        const int h = (int)(mins / 60), m = (int)(mins % 60);
        if (m) snprintf(buf, n, "in %dh %dm", h, m);
        else   snprintf(buf, n, "in %dh", h);
    } else {
        const int d = (int)(mins / 1440), h = (int)((mins % 1440) / 60);
        if (h) snprintf(buf, n, "in %dd %dh", d, h);
        else   snprintf(buf, n, "in %dd", d);
    }
}

// "just now" / "5m ago" / "3h ago" / "2d ago". `age` = now - then, seconds.
static inline void trip_fmt_ago(int64_t age, char* buf, size_t n) {
    if (n == 0) return;
    if (age < 60)          snprintf(buf, n, "just now");
    else if (age < 3600)   snprintf(buf, n, "%dm ago", (int)(age / 60));
    else if (age < 86400)  snprintf(buf, n, "%dh ago", (int)(age / 3600));
    else                   snprintf(buf, n, "%dd ago", (int)(age / 86400));
}

// Weather icon code (contract: sun|partly|cloud|rain|snow|storm|fog) → word.
// There is no icon font on the device, and a word reads fine from across a room.
static inline const char* trip_wx_word(const char* ic) {
    if (!ic || !*ic) return "";
    if (!strcmp(ic, "sun"))    return "Sunny";
    if (!strcmp(ic, "partly")) return "Partly cloudy";
    if (!strcmp(ic, "cloud"))  return "Cloudy";
    if (!strcmp(ic, "rain"))   return "Rain";
    if (!strcmp(ic, "snow"))   return "Snow";
    if (!strcmp(ic, "storm"))  return "Storms";
    if (!strcmp(ic, "fog"))    return "Fog";
    return ic;
}

// Message chimes stay quiet overnight (local time at `here`); the badge and
// screen still update. Alarms ignore this — they are meant to wake you.
static inline bool trip_quiet_hour(int hour) { return hour >= 22 || hour < 8; }

// ---- UTF-8 → what the device fonts can draw ----
// The bundled Styrene/Tiempos fonts are ASCII-only. Trip fonts add a small
// fallback set (trip_ui.cpp): ° – — ‘ ’ “ ” • …  Everything else is mapped to
// an ASCII look-alike or dropped (CJK has no font here — that is what addr_img
// is for). Never splits a multi-byte sequence when truncating.
static inline bool trip_cp_in_fallback(uint32_t cp) {
    switch (cp) {
    case 0xB0: case 0x2013: case 0x2014: case 0x2018: case 0x2019:
    case 0x201C: case 0x201D: case 0x2022: case 0x2026:
        return true;
    default:
        return false;
    }
}

static inline size_t trip_sanitize(const char* in, char* out, size_t outsz) {
    if (outsz == 0) return 0;
    size_t o = 0;
    const unsigned char* p = (const unsigned char*)(in ? in : "");
    bool last_space = true;   // also trims leading spaces
    while (*p) {
        uint32_t cp; int len;
        if (*p < 0x80)                { cp = *p; len = 1; }
        else if ((*p & 0xE0) == 0xC0) { cp = *p & 0x1F; len = 2; }
        else if ((*p & 0xF0) == 0xE0) { cp = *p & 0x0F; len = 3; }
        else if ((*p & 0xF8) == 0xF0) { cp = *p & 0x07; len = 4; }
        else { p++; continue; }                         // stray continuation byte
        bool ok = true;
        for (int i = 1; i < len; i++) {
            if ((p[i] & 0xC0) != 0x80) { ok = false; break; }
            cp = (cp << 6) | (p[i] & 0x3F);
        }
        if (!ok) { p++; continue; }

        const char* rep = nullptr;   // ASCII replacement
        char one[2] = {0, 0};
        if (cp == '\n' || cp == '\r' || cp == '\t') { one[0] = ' '; rep = one; }
        else if (cp >= 0x20 && cp < 0x7F) { one[0] = (char)cp; rep = one; }
        else if (cp == 0x2192 || cp == 0x21D2) rep = "->";
        else if (cp == 0x2190) rep = "<-";
        else if (cp == 0x2194) rep = "<->";
        else if (cp == 0xA0 || cp == 0x2009 || cp == 0x202F || cp == 0x3000) rep = " ";
        else if (cp == 0xD7)   rep = "x";
        else if (cp == 0xB7)   rep = "-";          // middle dot draws as a box on the panel
        else if (cp == 0x2212 || cp == 0x2010 || cp == 0x2011) rep = "-";
        else if (cp == 0x2032) rep = "'";
        else if (cp == 0x2033) rep = "\"";

        if (rep) {
            const size_t rl = strlen(rep);
            if (rep[0] == ' ' && rl == 1) {
                if (last_space) { p += len; continue; }   // collapse runs
                last_space = true;
            } else {
                last_space = false;
            }
            if (o + rl >= outsz) break;
            memcpy(out + o, rep, rl); o += rl;
        } else if (trip_cp_in_fallback(cp)) {
            if (o + (size_t)len >= outsz) break;
            memcpy(out + o, p, (size_t)len); o += (size_t)len;
            last_space = false;
        }
        // else: no glyph anywhere on the device → drop it
        p += len;
    }
    while (o > 0 && out[o - 1] == ' ') o--;           // trim trailing space
    out[o] = '\0';
    return o;
}

// ---- Serial provisioning: `wifi add <ssid> <password>` argument parsing ----
// SSID is either a bare word or "double quoted" (for SSIDs with spaces, e.g.
// "Rick's iPhone"); the password is the rest of the line verbatim (may contain
// spaces, may be empty for an open network). False if the SSID is missing or
// either part is too long for its buffer (ssid ≤ 32, password ≤ 63 by 802.11).
static inline bool trip_parse_wifi_add(const char* args, char* ssid, size_t ssid_sz,
                                       char* pass, size_t pass_sz) {
    if (!args || ssid_sz == 0 || pass_sz == 0) return false;
    while (*args == ' ') args++;
    const char* s; size_t sl;
    if (*args == '"') {
        s = ++args;
        const char* q = strchr(s, '"');
        if (!q) return false;
        sl = (size_t)(q - s);
        args = q + 1;
    } else {
        s = args;
        while (*args && *args != ' ') args++;
        sl = (size_t)(args - s);
    }
    if (sl == 0 || sl > 32 || sl >= ssid_sz) return false;
    if (*args == ' ') args++;          // exactly one separator; the rest is the password
    const size_t pl = strlen(args);
    if (pl > 63 || pl >= pass_sz) return false;
    if (pl > 0 && pl < 8) return false; // WPA2 minimum; empty = open network
    memcpy(ssid, s, sl); ssid[sl] = '\0';
    memcpy(pass, args, pl); pass[pl] = '\0';
    return true;
}

// 1bpp MSB-first bitmap (contract addr_img; 1 = ink). Bounds-checked pixel read.
static inline bool trip_bit(const uint8_t* bits, int w, int h, int x, int y) {
    if (x < 0 || y < 0 || x >= w || y >= h) return false;
    const int rb = (w + 7) / 8;
    return (bits[y * rb + x / 8] >> (7 - (x % 8))) & 1;
}

// Largest integer scale (1..4) at which a w×h image fits a max_w×max_h box.
static inline int trip_img_scale(int w, int h, int max_w, int max_h) {
    if (w <= 0 || h <= 0) return 0;
    int s = 4;
    while (s > 1 && (w * s > max_w || h * s > max_h)) s--;
    return (w * s <= max_w && h * s <= max_h) ? s : 0;
}

// ---- Voice (CONTRACT.md v2) ----

// Percent-encode for a URL query value (RFC 3986 unreserved kept). Always
// NUL-terminates; returns false if it had to truncate.
static inline bool trip_url_encode(const char* in, char* out, size_t n) {
    static const char* hex = "0123456789ABCDEF";
    size_t o = 0;
    if (n == 0) return false;
    for (const char* p = in; *p; p++) {
        const unsigned char c = (unsigned char)*p;
        const bool keep = (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
                          c == '-' || c == '_' || c == '.' || c == '~';
        const size_t need = keep ? 1 : 3;
        if (o + need >= n) { out[o] = '\0'; return false; }
        if (keep) out[o++] = (char)c;
        else { out[o++] = '%'; out[o++] = hex[c >> 4]; out[o++] = hex[c & 15]; }
    }
    out[o] = '\0';
    return true;
}

// Length of the "scheme://host[:port]" prefix of an absolute URL, 0 if none.
static inline size_t trip_url_origin_len(const char* url) {
    const char* p = strstr(url, "://");
    if (!p) return 0;
    p += 3;
    while (*p && *p != '/' && *p != '?' && *p != '#') p++;
    return (size_t)(p - url);
}

// The speak clip URL from the status (`speak.url`) resolved against the relay
// base. Relative ("/speak?...") is joined to the base origin. An absolute URL
// is accepted only on the relay's own https origin, so the device never sends
// its token (or opens TLS) anywhere else. False = refuse.
static inline bool trip_resolve_speak_url(const char* base, const char* url, char* out, size_t n) {
    if (!base || !url || !*url || n == 0) return false;
    const size_t bo = trip_url_origin_len(base);
    if (bo == 0 || strncmp(base, "https://", 8) != 0) return false;
    if (url[0] == '/') {
        if (bo + strlen(url) >= n) return false;
        memcpy(out, base, bo);
        strcpy(out + bo, url);
        return true;
    }
    const size_t uo = trip_url_origin_len(url);
    if (uo != bo || strncasecmp(url, base, bo) != 0) return false;
    if (strlen(url) >= n) return false;
    strcpy(out, url);
    return true;
}

// Voice chunks: whole ADPCM blocks, as close to 2 s as fits the contract's
// 16 KB body limit. 63 blocks x 256 B = 16128 B = 31815 samples = 1.99 s.
#define TRIP_VOICE_BLOCKS_PER_CHUNK  63
#define TRIP_VOICE_RATE              16000
#define TRIP_VOICE_MAX_MS            30000

// Elapsed recording time as "0:07".
static inline void trip_fmt_mmss(uint32_t ms, char* buf, size_t n) {
    const uint32_t s = ms / 1000;
    snprintf(buf, n, "%lu:%02lu", (unsigned long)(s / 60), (unsigned long)(s % 60));
}

// Level meter: peak sample magnitude -> 0..100 on a log scale (-50..0 dBFS),
// so normal speech moves the bar and only shouting fills it.
static inline int trip_level_pct(int peak) {
    if (peak <= 0) return 0;
    // 20*log10(peak/32768) without libm: count halvings (6.02 dB each).
    int db_x10 = 0;            // dB below full scale, x10
    int p = peak;
    while (p < 16384 && db_x10 < 600) { p <<= 1; db_x10 += 60; }
    // p is now in [16384, 32767]; linear interpolation inside the last 6 dB.
    db_x10 += (int)((32768 - p) * 60 / 16384);
    int pct = 100 - db_x10 * 2 / 10;   // 0 dB -> 100, -50 dB -> 0
    return pct < 0 ? 0 : (pct > 100 ? 100 : pct);
}

// ---- v3: weather glyphs ----
// The Rest screen draws a small glyph per place (no icon font on the device).
// `wx_now.*.code` is a WMO weather code (Open-Meteo); the older `wx[].ic`
// strings map onto the same set.
enum TripWxKind { TWX_NONE = 0, TWX_SUN, TWX_PARTLY, TWX_CLOUD, TWX_FOG, TWX_RAIN, TWX_SNOW, TWX_STORM };

static inline int trip_wmo_kind(int code) {
    if (code < 0)  return TWX_NONE;
    if (code == 0) return TWX_SUN;
    if (code <= 2) return TWX_PARTLY;                 // 1 mainly clear, 2 partly cloudy
    if (code == 3) return TWX_CLOUD;
    if (code == 45 || code == 48) return TWX_FOG;
    if (code >= 51 && code <= 67) return TWX_RAIN;     // drizzle, rain, freezing rain
    if (code >= 71 && code <= 77) return TWX_SNOW;
    if (code >= 80 && code <= 82) return TWX_RAIN;     // showers
    if (code == 85 || code == 86) return TWX_SNOW;
    if (code >= 95 && code <= 99) return TWX_STORM;
    return TWX_CLOUD;                                  // unknown but present: neutral
}

static inline int trip_ic_kind(const char* ic) {
    if (!ic || !*ic) return TWX_NONE;
    if (!strcmp(ic, "sun"))    return TWX_SUN;
    if (!strcmp(ic, "partly")) return TWX_PARTLY;
    if (!strcmp(ic, "cloud"))  return TWX_CLOUD;
    if (!strcmp(ic, "rain"))   return TWX_RAIN;
    if (!strcmp(ic, "snow"))   return TWX_SNOW;
    if (!strcmp(ic, "storm"))  return TWX_STORM;
    if (!strcmp(ic, "fog"))    return TWX_FOG;
    return TWX_CLOUD;
}

// ---- v3: chat thread ----
// A cheap fingerprint of the thread (ids in order), so the Chat screen only
// jumps to the newest message when something actually changed. FNV-1a.
static inline uint32_t trip_fnv1a(uint32_t h, const char* s) {
    if (!s) return h;
    while (*s) { h ^= (uint8_t)*s++; h *= 16777619u; }
    h ^= 0xFF; h *= 16777619u;                         // separator, so "ab","c" != "a","bc"
    return h;
}
#define TRIP_FNV_SEED 2166136261u

// ---- Voice: automatic gain + soft clip ----
// The ES7210 at its top PGA setting still gives speech peaks of only a few
// hundred to ~1500 at arm's length (measured on Rick's board, 16-bit). This
// lifts a message so its peaks land near TRIP_AGC_TARGET: the envelope
// follows peaks instantly and decays slowly (~1.1 s half-life), the gain
// drops at once when it gets louder and creeps back up when it gets quieter,
// capped at TRIP_AGC_MAX_Q8 so silence isn't pumped into hiss. Anything past
// the knee is bent smoothly toward full scale instead of clipping hard.
#define TRIP_AGC_TARGET   12000
#define TRIP_AGC_MAX_Q8   (16 * 256)    // 16x, +24 dB
#define TRIP_AGC_START_Q8 (8 * 256)     // first syllable: assume quiet
#define TRIP_AGC_KNEE     16384

struct TripAgc {
    int32_t gain_q8;   // current gain, 8.8 fixed point
    int32_t env;       // raw peak envelope
};

static inline void trip_agc_init(TripAgc* a) { a->gain_q8 = TRIP_AGC_START_Q8; a->env = 0; }

static inline int16_t trip_soft_clip(int32_t v) {
    const int32_t s = v < 0 ? -1 : 1;
    int32_t a = v < 0 ? -v : v;
    if (a > TRIP_AGC_KNEE) {
        const int32_t over = a - TRIP_AGC_KNEE, room = 32767 - TRIP_AGC_KNEE;
        a = TRIP_AGC_KNEE + (int32_t)((int64_t)over * room / (over + room));   // -> 32767, never past
    }
    return (int16_t)(s * a);
}

// Process one frame (~10 ms) in place; returns the frame's output peak.
static inline int trip_agc_process(TripAgc* a, int16_t* pcm, int n) {
    int peak = 0;
    for (int i = 0; i < n; i++) {
        const int v = pcm[i] < 0 ? -pcm[i] : pcm[i];
        if (v > peak) peak = v;
    }
    if (peak > a->env) a->env = peak;
    else               a->env -= a->env / 160;    // per 10 ms frame: ~1.1 s half-life
    int32_t want = a->env > 0 ? (int32_t)((int64_t)TRIP_AGC_TARGET * 256 / a->env) : TRIP_AGC_MAX_Q8;
    if (want > TRIP_AGC_MAX_Q8) want = TRIP_AGC_MAX_Q8;
    if (want < 256) want = 256;                       // never attenuate below 1x
    if (want < a->gain_q8) a->gain_q8 = want;         // louder: drop now
    else a->gain_q8 += (want - a->gain_q8 + 31) / 32; // quieter: creep up (~0.3 s)
    int out_peak = 0;
    for (int i = 0; i < n; i++) {
        const int16_t y = trip_soft_clip(((int32_t)pcm[i] * a->gain_q8) >> 8);
        pcm[i] = y;
        const int v = y < 0 ? -y : y;
        if (v > out_peak) out_peak = v;
    }
    return out_peak;
}

// Host unit test for trip_logic.h — the pure parts of Trip Buddy (countdown
// and "ago" text, °C→°F, alarm due window, UTF-8 sanitizing for the ASCII
// fonts, `wifi add` argument parsing, 1bpp bit order, image scale) — plus the
// voice pieces: IMA ADPCM against ffmpeg's adpcm_ima_wav, URL helpers, and
// the Clawd Face motion / poke detection (trip_motion.h). No
// Arduino/LVGL deps:
//
//   c++ -std=c++17 -I ../../src test_main.cpp -o t && ./t

#include "trip_logic.h"
#include "trip_adpcm.h"
#include "adpcm_vectors.h"
#include "trip_phrase_img.h"
#include "trip_motion.h"
#include <cstdio>
#include <cstring>

static int failures = 0;
#define CHECK(cond)                                                            \
    do {                                                                       \
        if (!(cond)) {                                                         \
            printf("FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond);             \
            ++failures;                                                        \
        }                                                                      \
    } while (0)
#define CHECK_STR(a, b)                                                        \
    do {                                                                       \
        if (strcmp((a), (b)) != 0) {                                           \
            printf("FAIL %s:%d  \"%s\" != \"%s\"\n", __FILE__, __LINE__, (a), (b)); \
            ++failures;                                                        \
        }                                                                      \
    } while (0)

static void test_countdown() {
    char b[32];
    trip_fmt_countdown(3 * 3600 + 20 * 60, b, sizeof b); CHECK_STR(b, "in 3h 20m");
    trip_fmt_countdown(3 * 3600, b, sizeof b);           CHECK_STR(b, "in 3h");
    trip_fmt_countdown(12 * 60, b, sizeof b);            CHECK_STR(b, "in 12m");
    trip_fmt_countdown(61, b, sizeof b);                 CHECK_STR(b, "in 2m");   // rounds up
    trip_fmt_countdown(30, b, sizeof b);                 CHECK_STR(b, "now");
    trip_fmt_countdown(-30, b, sizeof b);                CHECK_STR(b, "now");
    trip_fmt_countdown(-600, b, sizeof b);               CHECK_STR(b, "");
    trip_fmt_countdown(2 * 86400 + 4 * 3600, b, sizeof b); CHECK_STR(b, "in 2d 4h");
    trip_fmt_countdown(86400, b, sizeof b);              CHECK_STR(b, "in 1d");
}

static void test_ago() {
    char b[32];
    trip_fmt_ago(5, b, sizeof b);      CHECK_STR(b, "just now");
    trip_fmt_ago(300, b, sizeof b);    CHECK_STR(b, "5m ago");
    trip_fmt_ago(3 * 3600, b, sizeof b); CHECK_STR(b, "3h ago");
    trip_fmt_ago(2 * 86400, b, sizeof b); CHECK_STR(b, "2d ago");
}

static void test_temp_alarm() {
    CHECK(trip_c_to_f(0) == 32);
    CHECK(trip_c_to_f(7) == 45);      // 44.6
    CHECK(trip_c_to_f(-3) == 27);     // 26.6
    CHECK(trip_c_to_f(100) == 212);

    const int64_t at = 1766615100;    // contract example alarm
    CHECK(!trip_alarm_due(at - 1, at));
    CHECK(trip_alarm_due(at, at));
    CHECK(trip_alarm_due(at + 29 * 60, at));
    CHECK(!trip_alarm_due(at + 30 * 60, at));  // missed
    CHECK(!trip_alarm_due(1000, 900));         // clock never set
    CHECK(!trip_alarm_due(at, 0));
    CHECK(trip_quiet_hour(23) && trip_quiet_hour(3) && !trip_quiet_hour(8) && !trip_quiet_hour(21));
}

static void test_sanitize() {
    char o[64];
    trip_sanitize("XY 123 AAA \xE2\x86\x92 BBB", o, sizeof o);   CHECK_STR(o, "XY 123 AAA -> BBB");
    trip_sanitize("7\xC2\xB0" "C", o, sizeof o);                   CHECK_STR(o, "7\xC2\xB0" "C");  // ° kept (fallback font)
    trip_sanitize("Demo Hotel \xE6\x9C\xAD\xE5\xB9\x8C", o, sizeof o); CHECK_STR(o, "Demo Hotel");  // CJK dropped, trailing space trimmed
    trip_sanitize("  a\n\nb  ", o, sizeof o);                       CHECK_STR(o, "a b");
    trip_sanitize("\xE2\x80\x9Cq\xE2\x80\x9D", o, sizeof o);       CHECK_STR(o, "\xE2\x80\x9Cq\xE2\x80\x9D");
    trip_sanitize("bad \xFF\x80 byte", o, sizeof o);                CHECK_STR(o, "bad byte");
    trip_sanitize(nullptr, o, sizeof o);                            CHECK_STR(o, "");
    // Truncation never splits a multi-byte sequence.
    char t[6];
    trip_sanitize("ab\xE2\x80\xA6xyz", t, sizeof t);   // a b … x y z ; … is 3 bytes
    CHECK_STR(t, "ab\xE2\x80\xA6");
    char u[5];
    trip_sanitize("ab\xE2\x80\xA6xyz", u, sizeof u);   // room for 4 bytes: "ab" + not enough for …
    CHECK_STR(u, "ab");
}

static void test_wifi_add() {
    char s[33], p[64];
    CHECK(trip_parse_wifi_add("HomeNet hunter2hunter2", s, sizeof s, p, sizeof p));
    CHECK_STR(s, "HomeNet"); CHECK_STR(p, "hunter2hunter2");
    CHECK(trip_parse_wifi_add("\"Rick's iPhone\" pass word 123", s, sizeof s, p, sizeof p));
    CHECK_STR(s, "Rick's iPhone"); CHECK_STR(p, "pass word 123");
    CHECK(trip_parse_wifi_add("OpenCafe", s, sizeof s, p, sizeof p));
    CHECK_STR(s, "OpenCafe"); CHECK_STR(p, "");
    CHECK(!trip_parse_wifi_add("", s, sizeof s, p, sizeof p));
    CHECK(!trip_parse_wifi_add("\"unterminated pass", s, sizeof s, p, sizeof p));
    CHECK(!trip_parse_wifi_add("Net short", s, sizeof s, p, sizeof p));          // < 8 chars
    CHECK(!trip_parse_wifi_add("123456789012345678901234567890123 password", s, sizeof s, p, sizeof p)); // 33-char ssid
}

static void test_bits_scale() {
    // 10×2 image, MSB-first, (10+7)/8 = 2 bytes per row.
    const uint8_t bits[] = {0x80, 0x40, 0x01, 0x00};
    CHECK(trip_bit(bits, 10, 2, 0, 0));
    CHECK(!trip_bit(bits, 10, 2, 1, 0));
    CHECK(trip_bit(bits, 10, 2, 9, 0));     // byte 1, bit 6 (0x40) → x = 8 + 1 = 9
    CHECK(trip_bit(bits, 10, 2, 7, 1));
    CHECK(!trip_bit(bits, 10, 2, 10, 0));   // out of range
    CHECK(trip_img_scale(440, 96, 424, 202) == 0);  // too wide even at 1x → caller clips
    CHECK(trip_img_scale(400, 96, 424, 202) == 1);
    CHECK(trip_img_scale(128, 32, 424, 202) == 3);
    CHECK(trip_img_scale(100, 20, 424, 202) == 4);
}

static void test_adpcm() {
    const int nin = (int)(sizeof(ref_pcm) / sizeof(ref_pcm[0]));          // 1310
    const int nblk = (int)(sizeof(ref_adpcm) / IMA_BLOCK_BYTES);          // 3

    // Encoder, fed one sample at a time the way the recorder does, must give
    // ffmpeg's bytes exactly, including the zero-padded last block.
    ImaStream z;
    ima_stream_init(z);
    uint8_t out[3 * IMA_BLOCK_BYTES];
    int nb = 0;
    for (int i = 0; i < nin; i++)
        if (ima_stream_push(z, ref_pcm[i], out + nb * IMA_BLOCK_BYTES)) nb++;
    CHECK(nb == 2);
    CHECK(ima_stream_flush(z, out + nb * IMA_BLOCK_BYTES));
    nb++;
    CHECK(!ima_stream_flush(z, out));                  // nothing left
    CHECK(nb == nblk);
    int first_diff = -1;
    for (int i = 0; i < nblk * IMA_BLOCK_BYTES; i++)
        if (out[i] != ref_adpcm[i]) { first_diff = i; break; }
    if (first_diff >= 0) printf("  adpcm encode differs at byte %d: %02x vs %02x\n", first_diff,
                                out[first_diff], ref_adpcm[first_diff]);
    CHECK(first_diff < 0);

    // Decoder: ffmpeg's decode of the same stream, sample for sample.
    int16_t dec[IMA_BLOCK_SAMPLES];
    int mism = 0;
    for (int b = 0; b < nblk; b++) {
        const int n = ima_decode_block(ref_adpcm + b * IMA_BLOCK_BYTES, IMA_BLOCK_BYTES, dec);
        CHECK(n == IMA_BLOCK_SAMPLES);
        for (int i = 0; i < n; i++)
            if (dec[i] != ref_decoded[b * IMA_BLOCK_SAMPLES + i]) mism++;
    }
    CHECK(mism == 0);

    // Short final block (header + 10 bytes = 21 samples) decodes as a prefix.
    CHECK(ima_decode_block(ref_adpcm, 14, dec) == 21);
    CHECK(dec[20] == ref_decoded[20]);
    // Malformed header / sizes.
    uint8_t bad[8] = {0, 0, 89, 0, 0, 0, 0, 0};
    CHECK(ima_decode_block(bad, 8, dec) == 0);
    CHECK(ima_decode_block(ref_adpcm, 3, dec) == 0);

    // Step index carries across blocks; block 2 header from the spec layout.
    CHECK(ref_adpcm[256 + 2] == 60 && ref_adpcm[256 + 3] == 0);
    CHECK((int16_t)(ref_adpcm[256] | (ref_adpcm[257] << 8)) == ref_pcm[505]);

    // Chunk size within the contract's 16 KB.
    CHECK(TRIP_VOICE_BLOCKS_PER_CHUNK * IMA_BLOCK_BYTES <= 16384);
    CHECK(TRIP_VOICE_BLOCKS_PER_CHUNK * IMA_BLOCK_SAMPLES >= TRIP_VOICE_RATE * 198 / 100);
}

static void test_voice_helpers() {
    char b[160];
    CHECK(trip_url_encode("10592", b, sizeof b)); CHECK_STR(b, "10592");
    CHECK(trip_url_encode("a b&c/=?", b, sizeof b)); CHECK_STR(b, "a%20b%26c%2F%3D%3F");
    CHECK(!trip_url_encode("abcdef", b, 4)); CHECK_STR(b, "abc");

    const char* base = "https://abc.lambda-url.us-east-1.on.aws";
    CHECK(trip_resolve_speak_url(base, "/speak?id=7", b, sizeof b));
    CHECK_STR(b, "https://abc.lambda-url.us-east-1.on.aws/speak?id=7");
    CHECK(trip_resolve_speak_url(base, "https://abc.lambda-url.us-east-1.on.aws/speak?k=x&id=7", b, sizeof b));
    CHECK(!trip_resolve_speak_url(base, "https://evil.example/speak?id=7", b, sizeof b));
    CHECK(!trip_resolve_speak_url(base, "https://abc.lambda-url.us-east-1.on.aws.evil.example/s", b, sizeof b));
    CHECK(!trip_resolve_speak_url(base, "http://abc.lambda-url.us-east-1.on.aws/speak", b, sizeof b));
    CHECK(!trip_resolve_speak_url("http://insecure", "/speak", b, sizeof b));
    CHECK(!trip_resolve_speak_url(base, "", b, sizeof b));
    CHECK(trip_resolve_speak_url("https://h.example/prefix", "/speak?id=1", b, sizeof b));
    CHECK_STR(b, "https://h.example/speak?id=1");   // relative = from the origin

    trip_fmt_mmss(7400, b, sizeof b);  CHECK_STR(b, "0:07");
    trip_fmt_mmss(30000, b, sizeof b); CHECK_STR(b, "0:30");
    trip_fmt_mmss(61000, b, sizeof b); CHECK_STR(b, "1:01");

    CHECK(trip_level_pct(0) == 0);
    CHECK(trip_level_pct(32767) == 100);
    CHECK(trip_level_pct(16384) == 88);                // -6 dB
    CHECK(trip_level_pct(100) < 5);                    // about -50 dB
    CHECK(trip_level_pct(1000) > trip_level_pct(500));
}

static void test_agc() {
    // Quiet speech (peaks ~1000 raw: hardware measured ~500 at 30 dB, +7.5 dB PGA now) is lifted toward
    // the target; loud input is never hard-clipped; silence isn't pumped past 16x.
    TripAgc a;
    trip_agc_init(&a);
    int16_t f[160];
    int out = 0;
    for (int k = 0; k < 200; k++) {                 // 2 s of a 1000-peak tone
        for (int i = 0; i < 160; i++) f[i] = (int16_t)((i % 20) < 10 ? 1000 : -1000);
        out = trip_agc_process(&a, f, 160);
    }
    CHECK(out > 8000 && out < 16500);
    CHECK(a.gain_q8 <= TRIP_AGC_MAX_Q8);
    for (int i = 0; i < 160; i++) f[i] = (int16_t)((i % 2) ? 30000 : -30000);   // sudden shout
    out = trip_agc_process(&a, f, 160);
    CHECK(out <= 32767 && out >= 12000);
    CHECK(a.gain_q8 == 256);                         // dropped at once (want < 1x is floored)
    TripAgc q;
    trip_agc_init(&q);
    for (int k = 0; k < 300; k++) {
        for (int i = 0; i < 160; i++) f[i] = (int16_t)((i % 2) ? 20 : -20);
        trip_agc_process(&q, f, 160);
    }
    CHECK(q.gain_q8 == TRIP_AGC_MAX_Q8);
    CHECK(f[0] == -20 * 16 || f[0] == 20 * 16 || f[1] == 20 * 16);
    CHECK(trip_soft_clip(40000) <= 32767 && trip_soft_clip(-40000) >= -32767);
    CHECK(trip_soft_clip(1000) == 1000 && trip_soft_clip(-16384) == -16384);
    char o[16];
    trip_sanitize("a \xC2\xB7 b", o, sizeof o); CHECK_STR(o, "a - b");   // middle dot draws as a box
}

// Board alarms: wall-clock time in the Here zone, daily repeat across DST and
// a time-zone change (flight), each occurrence once.
static void test_local_alarms() {
    const char* LA = "PST8PDT,M3.2.0,M11.1.0";
    const char* TK = "JST-9";
    // Next 6:30 from just after Saturday's 6:30, the night DST starts: Sunday
    // 6:30 PDT is only 23 h later.
    CHECK(trip_next_hm(1804948200LL + 1, 6, 30, LA) == 1805031000LL);
    CHECK(trip_next_hm(1805031000LL, 6, 30, LA) == 1805031000LL);          // "at or after"
    CHECK(trip_next_hm(1805031000LL + 1, 6, 30, LA) == 1805117400LL);
    // Fall back: Saturday -> Sunday is 25 h.
    CHECK(trip_next_hm(1825507800LL + 1, 6, 30, LA) == 1825597800LL);
    // 2:30 doesn't exist on 2027-03-14 in LA: rings at 3:30 PDT (same instant).
    CHECK(trip_next_hm(1804948200LL + 1, 2, 30, LA) == 1805020200LL);

    // Daily alarm, Saturday rung (last = Sat 6:30): due on Sunday 6:30 PDT, not
    // a minute before, and once only.
    int64_t last = 1804948200LL;
    CHECK(trip_local_alarm_due(1805031000LL - 60, 6, 30, last, LA) == 0);
    CHECK(trip_local_alarm_due(1805031000LL, 6, 30, last, LA) == 1805031000LL);
    CHECK(trip_local_alarm_due(1805031000LL + 600, 6, 30, last, LA) == 1805031000LL);   // late, in window
    last = 1805031000LL;
    CHECK(trip_local_alarm_due(1805031000LL + 600, 6, 30, last, LA) == 0);              // rung already
    CHECK(trip_local_alarm_due(1805031000LL + 31 * 60, 6, 30, 0, LA) == 0);             // missed (> 30 min)
    // Saved at 6:35 for 6:30: last = save time, so it waits for tomorrow.
    CHECK(trip_local_alarm_due(1805031000LL + 360, 6, 30, 1805031000LL + 300, LA) == 0);
    CHECK(trip_local_alarm_next(1805031000LL + 360, 6, 30, 1805031000LL + 300, LA) == 1805117400LL);

    // Flight to Tokyo: rung Sat 6:30 in LA; the Here zone is now JST. The next
    // one is 6:30 Tokyo time (Sun 2027-03-14 06:30 JST), and it rings once.
    last = 1804948200LL;
    CHECK(trip_local_alarm_next(1804948200LL + 3600, 6, 30, last, TK) == 1804973400LL);
    CHECK(trip_local_alarm_due(1804973400LL + 5, 6, 30, last, TK) == 1804973400LL);
    last = 1804973400LL;
    CHECK(trip_local_alarm_due(1804973400LL + 900, 6, 30, last, TK) == 0);
    CHECK(trip_local_alarm_next(1804973400LL + 900, 6, 30, last, TK) == 1805059800LL);
    // ...and back in LA the next day the LA 6:30 still rings (newer than last).
    CHECK(trip_local_alarm_due(1805117400LL + 1, 6, 30, last, LA) == 1805117400LL);
    // No valid clock: never due.
    CHECK(trip_local_alarm_due(1000, 0, 16, 0, "UTC0") == 0);
}

// The Clawd alarm: one time, from when it was set; clears itself after
// ringing or once it is missed by more than the late window.
static void test_once_alarm() {
    const char* LA = "PST8PDT,M3.2.0,M11.1.0";
    const char* TK = "JST-9";
    // Set Sat 2027-03-13 23:00 PST for 6:30: rings Sun 6:30 PDT (DST night, 6.5 h).
    const int64_t set = 1804948200LL + 16 * 3600 + 30 * 60;           // Sat 6:30 PST + 16.5 h = 23:00
    CHECK(trip_once_alarm_at(set, 6, 30, LA) == 1805031000LL);
    // Set at 6:00 for 6:30: the same morning.
    CHECK(trip_once_alarm_at(1805031000LL - 1800, 6, 30, LA) == 1805031000LL);
    // Set at 6:30 exactly for 6:30: tomorrow (it was just now).
    CHECK(trip_once_alarm_at(1805031000LL, 6, 30, LA) == 1805117400LL);
    int64_t occ = 0;
    CHECK(trip_once_alarm_check(1805031000LL - 1, 6, 30, set, LA, &occ) == 0);
    CHECK(trip_once_alarm_check(1805031000LL, 6, 30, set, LA, &occ) == 1 && occ == 1805031000LL);
    CHECK(trip_once_alarm_check(1805031000LL + 29 * 60, 6, 30, set, LA, &occ) == 1);    // late, in window
    CHECK(trip_once_alarm_check(1805031000LL + 31 * 60, 6, 30, set, LA, &occ) == -1);   // missed: clear
    CHECK(trip_once_alarm_check(1805031000LL + 2 * 86400, 6, 30, set, LA, &occ) == -1); // still missed, not "tomorrow"
    // No clock when set (set_at 0) or now: waits.
    CHECK(trip_once_alarm_at(0, 6, 30, LA) == 0);
    CHECK(trip_once_alarm_check(1805031000LL, 6, 30, 0, LA, &occ) == 0);
    CHECK(trip_once_alarm_check(1000, 6, 30, set, LA, &occ) == 0);
    // Set in LA at 23:00, then Here becomes Tokyo: 6:30 Tokyo time after that moment.
    CHECK(trip_once_alarm_at(set, 6, 30, TK) == trip_next_hm(set + 1, 6, 30, TK));
    CHECK(trip_once_alarm_at(set, 6, 30, TK) > set);

    char b[24];
    trip_fmt_wake(6 * 3600 + 12 * 60, b, sizeof b); CHECK_STR(b, "6h 12m");
    trip_fmt_wake(6 * 3600 + 11 * 60 + 1, b, sizeof b); CHECK_STR(b, "6h 12m");   // rounds up
    trip_fmt_wake(7 * 3600, b, sizeof b);            CHECK_STR(b, "7h");
    trip_fmt_wake(12 * 60, b, sizeof b);             CHECK_STR(b, "12m");
    trip_fmt_wake(61, b, sizeof b);                  CHECK_STR(b, "2m");
    trip_fmt_wake(60, b, sizeof b);                  CHECK_STR(b, "1m");
    trip_fmt_wake(42, b, sizeof b);                  CHECK_STR(b, "42s");
    trip_fmt_wake(0, b, sizeof b);                   CHECK_STR(b, "now");
    trip_fmt_wake(23 * 3600 + 59 * 60, b, sizeof b); CHECK_STR(b, "23h 59m");
}

// Phrasebook: default language from the itinerary, and the audio image index.
static void put32(uint8_t* p, uint32_t v) { p[0] = v; p[1] = v >> 8; p[2] = v >> 16; p[3] = v >> 24; }
static void test_phrases() {
    CHECK(trip_phrase_lang_for("JST-9", "Tokyo") == 0);
    CHECK(trip_phrase_lang_for("JST-9", "") == 0);
    CHECK(trip_phrase_lang_for("HKT-8", "Hong Kong") == 1);
    CHECK(trip_phrase_lang_for("", "Kowloon") == 1);
    CHECK(trip_phrase_lang_for("CST-8", "Shanghai") == 2);
    CHECK(trip_phrase_lang_for("CST-8", "Macau") == 1);
    CHECK(trip_phrase_lang_for("PST8PDT,M3.2.0,M11.1.0", "San Francisco") == -1);
    CHECK(trip_phrase_lang_for(nullptr, nullptr) == -1);

    // 2 phrases x 3 languages, one 256-byte clip each.
    static uint8_t im[32 + 6 * 12 + 6 * 256];
    memset(im, 0, sizeof(im));
    memcpy(im, "TBPH", 4);
    im[4] = 1; im[6] = 3; im[7] = 1; im[8] = 2; im[10] = 0; im[11] = 1;   // v1, 3 langs, ADPCM, 2 phrases, 256 B
    put32(im + 12, 16000);
    put32(im + 16, 0xC0FFEE11u);
    put32(im + 20, sizeof(im));
    for (int i = 0; i < 6; i++) {
        put32(im + 32 + i * 12, 32 + 6 * 12 + i * 256);
        put32(im + 32 + i * 12 + 4, 256);
        put32(im + 32 + i * 12 + 8, 400);
    }
    TripPhraseImg h;
    CHECK(trip_phrase_img_check(im, 0x200000, 2, 3, 0xC0FFEE11u, &h) == TRIP_PHR_OK);
    CHECK(h.rate == 16000 && h.phrases == 2 && h.langs == 3);
    CHECK(trip_phrase_img_check(im, 0x200000, 2, 3, 0x12345678u, &h) == TRIP_PHR_STALE);
    CHECK(trip_phrase_img_check(im, 100, 2, 3, 0xC0FFEE11u, &h) == TRIP_PHR_BAD);      // bigger than the partition
    TripPhraseClip c;
    const uint32_t at = trip_phrase_entry_at(h, 1, 2);                                   // phrase 1, Mandarin
    CHECK(at == 32 + 5 * 12);
    CHECK(trip_phrase_entry_parse(h, im + at, &c) && c.offset == 32 + 6 * 12 + 5 * 256 && c.samples == 400);
    put32(im + at + 4, 512);                                                             // runs past the end
    CHECK(!trip_phrase_entry_parse(h, im + at, &c));
    uint8_t erased[32];
    memset(erased, 0xFF, sizeof(erased));
    CHECK(trip_phrase_img_check(erased, 0x200000, 2, 3, 0, &h) == TRIP_PHR_EMPTY);
    erased[0] = 'X';
    CHECK(trip_phrase_img_check(erased, 0x200000, 2, 3, 0, &h) == TRIP_PHR_BAD);

    // Extras: none in this image (zeros at 24..31).
    put32(im + at + 4, 256);
    CHECK(trip_phrase_img_check(im, 0x200000, 2, 3, 0xC0FFEE11u, &h) == TRIP_PHR_OK && h.x_n == 0);
    // Same image plus an extras table and one "WAKE" clip; the hash and the
    // phrase entries are unchanged, so it is still OK for the phrasebook.
    static uint8_t ix[sizeof(im) + 256 + 512];
    memcpy(ix, im, sizeof(im));
    const uint32_t xo = sizeof(im), xc = sizeof(im) + 256;
    memcpy(ix + xo, "WAKE", 4);
    put32(ix + xo + 4, xc);
    put32(ix + xo + 8, 512);
    put32(ix + xo + 12, 900);
    put32(ix + 20, sizeof(ix));
    put32(ix + 24, xo);
    ix[28] = 1; ix[29] = 0; ix[30] = 16; ix[31] = 0;
    CHECK(trip_phrase_img_check(ix, 0x200000, 2, 3, 0xC0FFEE11u, &h) == TRIP_PHR_OK);
    CHECK(h.x_n == 1 && h.x_off == xo);
    CHECK(trip_phrase_extra_parse(h, ix + trip_phrase_extra_at(h, 0), "WAKE", &c) && c.offset == xc && c.bytes == 512 &&
          c.samples == 900);
    CHECK(!trip_phrase_extra_parse(h, ix + trip_phrase_extra_at(h, 0), "NOPE", &c));
    // A stale image (other hash) still reports its extras (the alarm voice doesn't depend on the phrase list).
    CHECK(trip_phrase_img_check(ix, 0x200000, 2, 3, 0x12345678u, &h) == TRIP_PHR_STALE && h.x_n == 1);
    // A table that runs off the end is ignored; the phrases still play.
    put32(ix + 24, sizeof(ix) - 8);
    CHECK(trip_phrase_img_check(ix, 0x200000, 2, 3, 0xC0FFEE11u, &h) == TRIP_PHR_OK && h.x_n == 0);
    put32(ix + 24, 40);                                                                  // inside the phrase table
    CHECK(trip_phrase_img_check(ix, 0x200000, 2, 3, 0xC0FFEE11u, &h) == TRIP_PHR_OK && h.x_n == 0);
    put32(ix + 24, xo);
    ix[30] = 12;                                                                         // unknown entry size
    CHECK(trip_phrase_img_check(ix, 0x200000, 2, 3, 0xC0FFEE11u, &h) == TRIP_PHR_OK && h.x_n == 0);
}

// The generated audio image, if it is there (firmware/phrase_audio/phrases.bin,
// gitignored): header matches trip_phrases.h, every clip decodes with the
// device decoder and isn't silent.
#include "trip_phrases.h"
static void test_phrase_image_file() {
    FILE* f = fopen("../../phrase_audio/phrases.bin", "rb");
    if (!f) { printf("(no phrase_audio/phrases.bin - image check skipped)\n"); return; }
    static uint8_t buf[0x200000];
    const size_t n = fread(buf, 1, sizeof(buf), f);
    fclose(f);
    TripPhraseImg h;
    CHECK(trip_phrase_img_check(buf, 0x200000, TRIP_PHRASE_COUNT, TRIP_PHRASE_LANGS, TRIP_PHRASE_HASH, &h) == TRIP_PHR_OK);
    CHECK(h.bytes == n && h.rate == 16000);
    uint32_t total = 0;
    for (int p = 0; p < TRIP_PHRASE_COUNT; p++)
        for (int l = 0; l < TRIP_PHRASE_LANGS; l++) {
            TripPhraseClip c;
            if (!trip_phrase_entry_parse(h, buf + trip_phrase_entry_at(h, p, l), &c)) { CHECK(false); continue; }
            int peak = 0;
            uint32_t got = 0;
            int16_t pcm[IMA_BLOCK_SAMPLES];
            for (uint32_t o = 0; o < c.bytes; o += IMA_BLOCK_BYTES) {
                const int k = ima_decode_block(buf + c.offset + o, IMA_BLOCK_BYTES, pcm);
                CHECK(k == IMA_BLOCK_SAMPLES);
                for (int i = 0; i < k && got + i < c.samples; i++) peak = abs(pcm[i]) > peak ? abs(pcm[i]) : peak;
                got += k;
            }
            CHECK(got >= c.samples && c.samples > 16000 / 4);    // at least 0.25 s
            CHECK(peak > 16000);                                 // normalized to about -1 dBFS
            total += c.samples;
        }
    printf("phrases.bin: %u B, %.1f s of audio, all %d clips decode\n", (unsigned)n, total / 16000.0,
           TRIP_PHRASE_COUNT * TRIP_PHRASE_LANGS);
    // The Clawd alarm's voice, if this image has extras (made by the current generator).
    TripPhraseClip w;
    bool found = false;
    for (int i = 0; i < h.x_n && !found; i++) found = trip_phrase_extra_parse(h, buf + trip_phrase_extra_at(h, i), "WAKE", &w);
    if (!found) { printf("(phrases.bin has no WAKE clip - made before extras; the alarm would only beep)\n"); return; }
    int peak = 0;
    uint32_t got = 0;
    int16_t pcm[IMA_BLOCK_SAMPLES];
    for (uint32_t o = 0; o < w.bytes; o += IMA_BLOCK_BYTES) {
        const int k = ima_decode_block(buf + w.offset + o, IMA_BLOCK_BYTES, pcm);
        CHECK(k == IMA_BLOCK_SAMPLES);
        for (int i = 0; i < k && got + i < w.samples; i++) peak = abs(pcm[i]) > peak ? abs(pcm[i]) : peak;
        got += k;
    }
    CHECK(w.samples > 16000 && w.samples < 16000 * 4 && peak > 16000);   // 1-4 s, normalized
    printf("phrases.bin: WAKE clip %.2f s, %u B\n", w.samples / 16000.0, (unsigned)w.bytes);
}

// ---- Clawd Face motion + pokes (trip_motion.h) ----
// Runs a simulated pose/shake (the same generator as `face sim ...`) for ms
// and records which events fired and when.
struct MotionRun { int count[6]; uint32_t first[6]; };
static MotionRun run_motion(TripMotion* m, uint8_t pose, float deg, uint8_t shake, uint32_t ms) {
    MotionRun r;
    memset(&r, 0, sizeof r);
    for (uint32_t t = 0; t < ms; t += TM_SAMPLE_MS) {
        float x, y, z;
        trip_motion_synth(pose, deg, shake, t, &x, &y, &z);
        const TmEvent e = trip_motion_step(m, x, y, z);
        if (e) { if (!r.count[e]) r.first[e] = t; r.count[e]++; }
    }
    return r;
}

static void test_motion() {
    TripMotion m;
    // Standing still: nothing at all.
    trip_motion_reset(&m);
    MotionRun r = run_motion(&m, TM_POSE_UPRIGHT, 0, TM_SHK_NONE, 5000);
    for (int i = 1; i < 6; i++) CHECK(r.count[i] == 0);
    CHECK(m.tilt_x == 0 && m.tilt_y == 0 && !m.tilted);

    // Lying face up: no tilt, no sleep.
    trip_motion_reset(&m);
    r = run_motion(&m, TM_POSE_FLAT, 0, TM_SHK_NONE, 5000);
    for (int i = 1; i < 6; i++) CHECK(r.count[i] == 0);

    // Small shake: one wobble, no dizzy.
    trip_motion_reset(&m);
    run_motion(&m, TM_POSE_UPRIGHT, 0, TM_SHK_NONE, 400);
    r = run_motion(&m, TM_POSE_UPRIGHT, 0, TM_SHK_SMALL, 3000);
    CHECK(r.count[TM_EV_SHAKE_SMALL] == 1 && r.count[TM_EV_SHAKE_BIG] == 0);
    CHECK(r.first[TM_EV_SHAKE_SMALL] < 600);
    // ...and after it settles, another small shake fires again.
    r = run_motion(&m, TM_POSE_UPRIGHT, 0, TM_SHK_SMALL, 3000);
    CHECK(r.count[TM_EV_SHAKE_SMALL] == 1);

    // Big shake: dizzy fast (a wobble may come first, then the big one).
    trip_motion_reset(&m);
    run_motion(&m, TM_POSE_UPRIGHT, 0, TM_SHK_NONE, 400);
    r = run_motion(&m, TM_POSE_UPRIGHT, 0, TM_SHK_BIG, 3000);
    CHECK(r.count[TM_EV_SHAKE_BIG] == 1 && r.first[TM_EV_SHAKE_BIG] < 600);

    // Long moderate shake: wobble first, dizzy once it lasts.
    trip_motion_reset(&m);
    run_motion(&m, TM_POSE_UPRIGHT, 0, TM_SHK_NONE, 400);
    r = run_motion(&m, TM_POSE_UPRIGHT, 0, TM_SHK_LONG, 4000);
    CHECK(r.count[TM_EV_SHAKE_SMALL] == 1 && r.count[TM_EV_SHAKE_BIG] == 1);
    CHECK(r.first[TM_EV_SHAKE_SMALL] < r.first[TM_EV_SHAKE_BIG]);
    CHECK(r.first[TM_EV_SHAKE_BIG] >= TM_LONG_MS && r.first[TM_EV_SHAKE_BIG] < 2500);

    // One knock (a single 1.5 g spike, like setting him down): no shake.
    trip_motion_reset(&m);
    run_motion(&m, TM_POSE_UPRIGHT, 0, TM_SHK_NONE, 400);
    int ev = 0;
    ev |= 1 << trip_motion_step(&m, 1.5f, -1.0f, 0.0f);
    for (int i = 0; i < 50; i++) ev |= 1 << trip_motion_step(&m, 0.0f, -1.0f, 0.0f);
    CHECK(!(ev & (1 << TM_EV_SHAKE_SMALL)) && !(ev & (1 << TM_EV_SHAKE_BIG)));

    // Tilt: right side down 25 deg -> eyes slide right (+x), one event; 8 deg = level.
    trip_motion_reset(&m);
    run_motion(&m, TM_POSE_UPRIGHT, 0, TM_SHK_NONE, 400);
    r = run_motion(&m, TM_POSE_TILT, 25, TM_SHK_NONE, 2000);
    CHECK(r.count[TM_EV_TILT] == 1 && m.tilted && m.tilt_x > 0.3f && m.tilt_y == 0);
    r = run_motion(&m, TM_POSE_TILT, -40, TM_SHK_NONE, 2000);   // the other way, past full
    CHECK(m.tilt_x < -0.99f);
    r = run_motion(&m, TM_POSE_TILT, 8, TM_SHK_NONE, 2000);
    CHECK(!m.tilted && m.tilt_x == 0);
    r = run_motion(&m, TM_POSE_TILT, 12, TM_SHK_NONE, 2000);    // inside the hysteresis band
    CHECK(!m.tilted && r.count[TM_EV_TILT] == 0);

    // Face down: asleep after ~2 s, not before; awake when turned up.
    trip_motion_reset(&m);
    run_motion(&m, TM_POSE_UPRIGHT, 0, TM_SHK_NONE, 400);
    r = run_motion(&m, TM_POSE_DOWN, 0, TM_SHK_NONE, 4000);
    CHECK(r.count[TM_EV_FACE_DOWN] == 1);
    CHECK(r.first[TM_EV_FACE_DOWN] >= TM_DOWN_MS && r.first[TM_EV_FACE_DOWN] < TM_DOWN_MS + 800);
    CHECK(r.count[TM_EV_TILT] == 0);
    r = run_motion(&m, TM_POSE_DOWN, 0, TM_SHK_SMALL, 3000);     // shaken while asleep: still down
    CHECK(r.count[TM_EV_FACE_UP] == 0 && m.down);
    r = run_motion(&m, TM_POSE_UPRIGHT, 0, TM_SHK_NONE, 2000);
    CHECK(r.count[TM_EV_FACE_UP] == 1 && r.first[TM_EV_FACE_UP] < 500 && !m.down);
    // Face down but moving (in a bag, held): no sleep.
    trip_motion_reset(&m);
    r = run_motion(&m, TM_POSE_DOWN, 0, TM_SHK_LONG, 2500);
    CHECK(r.count[TM_EV_FACE_DOWN] == 0);
}

static void test_pokes() {
    TripPokes p;
    memset(&p, 0, sizeof p);
    CHECK(!trip_poke_rapid(&p, 1000));
    CHECK(!trip_poke_rapid(&p, 1500));
    CHECK(trip_poke_rapid(&p, 2400));            // 3 in 1.4 s
    CHECK(!trip_poke_rapid(&p, 2600));           // starts over
    CHECK(!trip_poke_rapid(&p, 2800));
    CHECK(trip_poke_rapid(&p, 3000));
    memset(&p, 0, sizeof p);
    CHECK(!trip_poke_rapid(&p, 0));
    CHECK(!trip_poke_rapid(&p, 1500));
    CHECK(!trip_poke_rapid(&p, 3000));           // 3 in 3 s: too slow
    CHECK(trip_poke_rapid(&p, 3400));            // but 1500, 3000, 3400 is quick enough
    CHECK(!trip_tap_moved(10, 10) && trip_tap_moved(20, 20) && trip_tap_moved(0, -30));
}

int main() {
    test_countdown();
    test_ago();
    test_temp_alarm();
    test_sanitize();
    test_wifi_add();
    test_bits_scale();
    test_adpcm();
    test_voice_helpers();
    test_agc();
    test_local_alarms();
    test_once_alarm();
    test_phrases();
    test_phrase_image_file();
    test_motion();
    test_pokes();
    if (failures) { printf("%d failure(s)\n", failures); return 1; }
    printf("trip_logic: all tests passed\n");
    return 0;
}

#pragma once
// Trip Buddy phrasebook audio image ("phrases" data partition at 0x800000,
// written by firmware/tools/make_phrase_audio.sh + flash_phrase_audio.sh).
// Pure helpers, no Arduino/IDF includes, so test/test_trip_logic checks them.
//
// Little-endian layout:
//   0  "TBPH"   4 u16 version (1)   6 u8 languages   7 u8 format (1 = IMA ADPCM)
//   8  u16 phrases   10 u16 block bytes (256)   12 u32 sample rate
//   16 u32 content hash (== TRIP_PHRASE_HASH in trip_phrases.h)   20 u32 image bytes
//   24 u32 extras table offset (0 = none)   28 u16 extras   30 u16 extra entry bytes (16)
//   32 entries[phrases * languages] of {u32 offset, u32 bytes, u32 samples},
//      index = phrase * languages + lang; then the clips (whole 256-byte blocks).
//
// Extras (added for the Clawd alarm's "Good morning!") are clips that are not
// phrases: {char tag[4], u32 offset, u32 bytes, u32 samples}, found by tag.
// They are outside the hash, so adding one doesn't make the phrasebook think
// its audio is out of date; an image from before extras has zeros at 24..31
// and simply has none (the alarm then just beeps). Firmware from before
// extras never reads bytes 24..31.

#include <stdint.h>
#include <stddef.h>
#include <string.h>

#define TRIP_PHR_HDR_BYTES    32
#define TRIP_PHR_ENTRY_BYTES  12
#define TRIP_PHR_X_ENTRY_BYTES 16
#define TRIP_PHR_X_MAX        16

enum TripPhraseImgStatus {
    TRIP_PHR_OK = 0,
    TRIP_PHR_EMPTY,        // erased flash / never written
    TRIP_PHR_BAD,          // not our format, or doesn't fit the partition
    TRIP_PHR_STALE,        // a valid image for a different phrase list (hash)
};

struct TripPhraseImg {
    uint16_t phrases;
    uint8_t  langs;
    uint32_t rate;
    uint32_t hash;
    uint32_t bytes;
    uint32_t x_off;            // extras table (x_n = 0: none, or not valid)
    uint16_t x_n;
};

struct TripPhraseClip {
    uint32_t offset, bytes, samples;
};

static inline uint32_t trip_phr_u32(const uint8_t* p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}
static inline uint16_t trip_phr_u16(const uint8_t* p) { return (uint16_t)(p[0] | (p[1] << 8)); }

// hdr: the first 32 bytes of the partition.
static inline TripPhraseImgStatus trip_phrase_img_check(const uint8_t* hdr, uint32_t part_size,
                                                        uint16_t want_phrases, uint8_t want_langs,
                                                        uint32_t want_hash, TripPhraseImg* out) {
    if (trip_phr_u32(hdr) == 0xFFFFFFFFu) return TRIP_PHR_EMPTY;
    if (memcmp(hdr, "TBPH", 4) || trip_phr_u16(hdr + 4) != 1 || hdr[7] != 1 || trip_phr_u16(hdr + 10) != 256)
        return TRIP_PHR_BAD;
    TripPhraseImg im;
    im.langs = hdr[6];
    im.phrases = trip_phr_u16(hdr + 8);
    im.rate = trip_phr_u32(hdr + 12);
    im.hash = trip_phr_u32(hdr + 16);
    im.bytes = trip_phr_u32(hdr + 20);
    const uint32_t table_end = TRIP_PHR_HDR_BYTES + (uint32_t)im.phrases * im.langs * TRIP_PHR_ENTRY_BYTES;
    im.x_off = trip_phr_u32(hdr + 24);
    im.x_n = trip_phr_u16(hdr + 28);
    if (!im.x_off || im.x_n == 0 || im.x_n > TRIP_PHR_X_MAX || trip_phr_u16(hdr + 30) != TRIP_PHR_X_ENTRY_BYTES ||
        im.x_off < table_end || im.x_off > im.bytes ||
        (uint32_t)im.x_n * TRIP_PHR_X_ENTRY_BYTES > im.bytes - im.x_off) {
        im.x_off = 0;                      // no extras (or a table that doesn't fit): phrases still play
        im.x_n = 0;
    }
    if (out) *out = im;
    if (im.bytes > part_size || table_end > im.bytes || im.rate < 8000 || im.rate > 48000) return TRIP_PHR_BAD;
    if (im.hash != want_hash || im.phrases != want_phrases || im.langs != want_langs) return TRIP_PHR_STALE;
    return TRIP_PHR_OK;
}

// Byte offset of a clip's table entry.
static inline uint32_t trip_phrase_entry_at(const TripPhraseImg& im, int phrase, int lang) {
    return TRIP_PHR_HDR_BYTES + ((uint32_t)phrase * im.langs + (uint32_t)lang) * TRIP_PHR_ENTRY_BYTES;
}

// e: the 12 entry bytes. False if the clip doesn't lie inside the image.
static inline bool trip_phrase_entry_parse(const TripPhraseImg& im, const uint8_t* e, TripPhraseClip* c) {
    c->offset = trip_phr_u32(e);
    c->bytes = trip_phr_u32(e + 4);
    c->samples = trip_phr_u32(e + 8);
    return c->bytes > 0 && c->bytes % 256 == 0 && c->offset >= TRIP_PHR_HDR_BYTES &&
           c->offset <= im.bytes && c->bytes <= im.bytes - c->offset;
}

// Extra clip i's table entry (16 bytes) and its parse: true if the tag matches
// and the clip lies inside the image.
static inline uint32_t trip_phrase_extra_at(const TripPhraseImg& im, int i) {
    return im.x_off + (uint32_t)i * TRIP_PHR_X_ENTRY_BYTES;
}
static inline bool trip_phrase_extra_parse(const TripPhraseImg& im, const uint8_t* e, const char* tag, TripPhraseClip* c) {
    return !memcmp(e, tag, 4) && trip_phrase_entry_parse(im, e + 4, c);
}

// Which phrasebook language fits where Rick is: 0 = Japanese, 1 = Cantonese,
// 2 = Mandarin (TRIP_LANG_* order), or -1 when the place says nothing (home,
// in the air): the caller then tries `dest`, then Japanese. Decided by the
// POSIX zone name first (JST, HKT; CST-8 is mainland China / Taiwan time),
// then the city name.
static inline int trip_phrase_lang_for(const char* posix, const char* city) {
    if (posix && *posix) {
        if (!strncmp(posix, "JST", 3)) return 0;
        if (!strncmp(posix, "HKT", 3)) return 1;
        if (!strncmp(posix, "<+08>", 5) || !strncmp(posix, "CST-8", 5)) {
            // Macau shares Cantonese; everything else on +8 here is mainland.
            if (city && (strstr(city, "Macau") || strstr(city, "Macao"))) return 1;
            return 2;
        }
    }
    if (city && *city) {
        static const char* const yue[] = {"Hong Kong", "Kowloon", "Macau", "Macao", "Lantau", "Tsim Sha Tsui"};
        for (size_t i = 0; i < sizeof(yue) / sizeof(yue[0]); i++) if (strstr(city, yue[i])) return 1;
        static const char* const zh[] = {"Shenzhen", "Guangzhou", "Shanghai", "Beijing", "Taipei"};
        for (size_t i = 0; i < sizeof(zh) / sizeof(zh[0]); i++) if (strstr(city, zh[i])) return 2;
    }
    return -1;
}

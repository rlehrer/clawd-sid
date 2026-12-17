#pragma once
// IMA ADPCM (Intel/DVI), WAV block layout, mono — the voice format of
// CONTRACT.md v2. No Arduino or ESP-IDF includes, so the host test
// (test/test_trip_logic) builds it too.
//
// Block = 256 bytes:
//   int16 LE  first sample of the block (also the predictor's start value)
//   uint8     step index (0..88)
//   uint8     0
//   252 bytes of 4-bit codes, low nibble first -> 504 more samples
// So each block holds 505 samples, about 31.6 ms at 16 kHz. The step index
// carries over from one block to the next, and the predictor restarts from
// the header sample. A last partial block is zero-padded to a full block, as
// ffmpeg's adpcm_ima_wav encoder does. The host test checks the encoder and
// decoder byte for byte against ffmpeg.

#include <stdint.h>
#include <stddef.h>

#define IMA_BLOCK_BYTES     256
#define IMA_BLOCK_SAMPLES   505   // 1 + (256 - 4) * 2

static const int16_t ima_step_table[89] = {
    7, 8, 9, 10, 11, 12, 13, 14, 16, 17, 19, 21, 23, 25, 28, 31, 34, 37, 41, 45,
    50, 55, 60, 66, 73, 80, 88, 97, 107, 118, 130, 143, 157, 173, 190, 209, 230,
    253, 279, 307, 337, 371, 408, 449, 494, 544, 598, 658, 724, 796, 876, 963,
    1060, 1166, 1282, 1411, 1552, 1707, 1878, 2066, 2272, 2499, 2749, 3024, 3327,
    3660, 4026, 4428, 4871, 5358, 5894, 6484, 7132, 7845, 8630, 9493, 10442,
    11487, 12635, 13899, 15289, 16818, 18500, 20350, 22385, 24623, 27086, 29794,
    32767
};

static const int8_t ima_index_table[16] = {
    -1, -1, -1, -1, 2, 4, 6, 8,
    -1, -1, -1, -1, 2, 4, 6, 8
};

struct ImaState {
    int32_t pred;    // last reconstructed sample
    int32_t index;   // step index, 0..88
};

static inline int32_t ima_clamp16(int32_t v) { return v > 32767 ? 32767 : (v < -32768 ? -32768 : v); }

// Decode one 4-bit code, updating the state.
static inline int16_t ima_decode_nibble(ImaState& s, uint8_t code) {
    const int32_t step = ima_step_table[s.index];
    int32_t diff = step >> 3;
    if (code & 4) diff += step;
    if (code & 2) diff += step >> 1;
    if (code & 1) diff += step >> 2;
    s.pred = ima_clamp16((code & 8) ? s.pred - diff : s.pred + diff);
    s.index += ima_index_table[code & 15];
    if (s.index < 0) s.index = 0;
    if (s.index > 88) s.index = 88;
    return (int16_t)s.pred;
}

// Encode one sample to a 4-bit code, updating the state exactly as the
// decoder will.
static inline uint8_t ima_encode_sample(ImaState& s, int16_t sample) {
    int32_t step = ima_step_table[s.index];
    int32_t diff = (int32_t)sample - s.pred;
    uint8_t code = 0;
    if (diff < 0) { code = 8; diff = -diff; }
    int32_t vpdiff = step >> 3;
    if (diff >= step) { code |= 4; diff -= step; vpdiff += step; }
    step >>= 1;
    if (diff >= step) { code |= 2; diff -= step; vpdiff += step; }
    step >>= 1;
    if (diff >= step) { code |= 1; vpdiff += step; }
    s.pred = ima_clamp16((code & 8) ? s.pred - vpdiff : s.pred + vpdiff);
    s.index += ima_index_table[code];
    if (s.index < 0) s.index = 0;
    if (s.index > 88) s.index = 88;
    return code;
}

// Encode IMA_BLOCK_SAMPLES samples into one IMA_BLOCK_BYTES block. `s.index`
// carries in from the previous block (start a stream with {0, 0}).
static inline void ima_encode_block(ImaState& s, const int16_t* in, uint8_t* out) {
    s.pred = in[0];
    out[0] = (uint8_t)(in[0] & 0xFF);
    out[1] = (uint8_t)((uint16_t)in[0] >> 8);
    out[2] = (uint8_t)s.index;
    out[3] = 0;
    for (int i = 0; i < (IMA_BLOCK_BYTES - 4); i++) {
        const uint8_t lo = ima_encode_sample(s, in[1 + 2 * i]);
        const uint8_t hi = ima_encode_sample(s, in[2 + 2 * i]);
        out[4 + i] = (uint8_t)(lo | (hi << 4));
    }
}

// Decode one block (len 4..IMA_BLOCK_BYTES; a short final block is allowed)
// into out[]. Returns the number of samples written: 1 + 2 * (len - 4),
// or 0 for a malformed header.
static inline int ima_decode_block(const uint8_t* in, size_t len, int16_t* out) {
    if (len < 4 || len > IMA_BLOCK_BYTES || in[2] > 88) return 0;
    ImaState s;
    s.pred = (int16_t)(uint16_t)(in[0] | (in[1] << 8));
    s.index = in[2];
    out[0] = (int16_t)s.pred;
    int n = 1;
    for (size_t i = 4; i < len; i++) {
        out[n++] = ima_decode_nibble(s, in[i] & 0x0F);
        out[n++] = ima_decode_nibble(s, in[i] >> 4);
    }
    return n;
}

// Streaming encoder: push samples in any batch size and get whole blocks out.
// ima_stream_flush() zero-pads a partial last block (returns false if empty).
struct ImaStream {
    ImaState st;
    int16_t  pend[IMA_BLOCK_SAMPLES];
    int      n;
};

static inline void ima_stream_init(ImaStream& z) { z.st.pred = 0; z.st.index = 0; z.n = 0; }

// Adds one sample; when a block completes, writes it to `block` and returns true.
static inline bool ima_stream_push(ImaStream& z, int16_t sample, uint8_t* block) {
    z.pend[z.n++] = sample;
    if (z.n < IMA_BLOCK_SAMPLES) return false;
    ima_encode_block(z.st, z.pend, block);
    z.n = 0;
    return true;
}

static inline bool ima_stream_flush(ImaStream& z, uint8_t* block) {
    if (z.n == 0) return false;
    for (int i = z.n; i < IMA_BLOCK_SAMPLES; i++) z.pend[i] = 0;
    ima_encode_block(z.st, z.pend, block);
    z.n = 0;
    return true;
}

#pragma once
#include <stdint.h>
#include <stddef.h>

// Board-agnostic ES8311 + I2S chime engine. A board's sound.cpp fills in a
// ChimeConfig (its I2S pins, codec address, volume, and a power-amp enable
// hook) and calls chime_init() once; chime_play() then streams the embedded
// reset clip (bell_pcm.h) to the codec in a one-shot FreeRTOS task so the LVGL
// loop never blocks. The embedded PCM is 44.1 kHz / 16-bit / stereo, so
// cfg.sample_rate must be 44100 for correct-pitch playback.
//
// amp_enable is the only part that differs structurally between boards: the
// 2.16 toggles a GPIO, the 1.8 drives an XCA9554 expander line. May be null.

typedef void (*amp_enable_fn)(bool on);

struct ChimeConfig {
    int          mclk, bclk, ws, dout, din;  // I2S GPIOs
    int          sample_rate;                // must match the embedded PCM (44100)
    uint8_t      es8311_addr;                // codec I2C address (0x18)
    uint8_t      volume;                     // 0..100
    amp_enable_fn amp_enable;                // power-amp on/off hook (nullable)
};

// Bring up I2S + the ES8311 codec. Returns true on success; false leaves the
// engine inert (chime_play becomes a no-op). Wire/I2C must already be up.
bool chime_init(const ChimeConfig& cfg);

// Queue one playback of the embedded clip (non-blocking). No-op if not ready
// or already playing.
void chime_play(void);

// Short UI cues for the hold-to-pair gesture. Synthesized on the fly instead
// of embedded as PCM — two more clips would cost far more flash than the
// oscillator costs code, and these want to be plain beeps, not bells.
//   ARMED  — one blip the moment releasing would pair ("now")
//   PAIRED — a rising two-tone confirming the bonds were cleared
// Non-blocking and gated by the same busy flag as chime_play().
//   GAME_*  — short blips for the Trip Buddy game (hit, ship lost, bonus).
enum chime_cue_t {
    CHIME_CUE_PAIR_ARMED,
    CHIME_CUE_PAIRED,
    CHIME_CUE_GAME_HIT,
    CHIME_CUE_GAME_LOSE,
    CHIME_CUE_GAME_BONUS,
    CHIME_CUE_CHIRP,          // Trip Buddy heads-up alarm: one short two-note chirp
    CHIME_CUE_CHIRP2,         // the same twice: printer failed / needs attention
    CHIME_CUE_WAKE_BEEP,      // Clawd alarm: three quick beeps, repeated until a tap
    // Trip Buddy Clawd Face reactions (trip_face.cpp): pokes and motion.
    CHIME_CUE_FACE_POKE,      // poked in the eye: "Hey!" blip
    CHIME_CUE_FACE_GRUMPY,    // poked again and again: low grumble
    CHIME_CUE_FACE_GIGGLE,    // ...then "Hehe": three quick high notes
    CHIME_CUE_FACE_LOOK,      // tap / drag elsewhere: a tiny tick as the eyes turn
    CHIME_CUE_FACE_WOBBLE,    // small shake: warble
    CHIME_CUE_FACE_DIZZY,     // big or long shake: falling slide
    CHIME_CUE_FACE_SLIDE,     // tilted: a short down-step as the eyes slide
    CHIME_CUE_FACE_SLEEP,     // face down, asleep: soft falling two-tone
    CHIME_CUE_FACE_WAKE,      // turned back up: rising two-tone
};
void chime_play_cue(chime_cue_t cue);

// Currently a no-op (playback runs in its own task); kept for HAL symmetry.
void chime_tick(void);

// ---- Sharing the bus with a voice stream (Trip Buddy v2) ----
// chime_claim() waits (up to wait_ms) for any chime to finish, then holds the
// I2S bus for the caller at `rate` (16-bit stereo frames, both directions) and
// retunes the ES8311 to match. Chimes requested meanwhile are skipped.
// chime_release() restores cfg.sample_rate. Callable from any task.
bool   chime_claim(uint32_t rate, uint32_t wait_ms);
void   chime_release(void);
size_t chime_read(void* frames, size_t bytes);         // blocking, 1 s timeout
size_t chime_write(const void* frames, size_t bytes);  // blocking
void   chime_amp(bool on);                             // cfg.amp_enable, if any

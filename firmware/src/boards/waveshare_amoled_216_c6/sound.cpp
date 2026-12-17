#include "../../hal/sound_hal.h"
#include "board.h"

#include <Arduino.h>
#include "../../chime.h"

// C6 AMOLED-2.16: ES8311 codec + on-board speaker, same chime engine as the
// S3 2.16 (../../chime.cpp). Pins in board.h come from Waveshare's own audio
// example for this board. There is no amp-enable GPIO (the PA is always
// powered), so amp_enable stays null.
//
// UNVERIFIED ON HARDWARE (added for Trip Buddy alarms, 2026-12-14). If the
// chime is silent, check the boot log for "chime: ES8311 ready"; if it says
// ready but nothing plays, the amp may be gated by the board's TCA9554 after
// all (board.h notes one exists "only for audio").

void sound_hal_init(void) {
    const ChimeConfig cfg = {
        SND_I2S_MCLK, SND_I2S_BCLK, SND_I2S_WS, SND_I2S_DOUT, SND_I2S_DIN,
        SND_SAMPLE_RATE, SND_ES8311_ADDR, 75, nullptr
    };
    chime_init(cfg);
}

void sound_hal_play_reset(void) { chime_play(); }
void sound_hal_tick(void)       { chime_tick(); }

void sound_hal_play_pair_armed(void) { chime_play_cue(CHIME_CUE_PAIR_ARMED); }
void sound_hal_play_paired(void)     { chime_play_cue(CHIME_CUE_PAIRED); }

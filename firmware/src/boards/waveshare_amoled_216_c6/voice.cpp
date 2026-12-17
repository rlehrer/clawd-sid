// Voice audio for the C6 AMOLED-2.16: ES7210 microphones in, ES8311 speaker
// out, on the I2S bus the chime engine already owns (full duplex, both
// channels created by chime_init). See hal/voice_hal.h.
//
// The ES7210 register sequence follows Espressif's esp_codec_dev es7210.c
// (Apache-2.0, the driver Waveshare's 07_Audio_Test uses) for the case we
// need: I2S slave, 16-bit, standard (non-TDM) format, MIC1 + MIC2. In that
// mode SDOUT1 carries MIC1 in the left slot and MIC2 in the right. MCLK is
// 256 x fs from the ESP (4.096 MHz at 16 kHz), matching the driver's
// {4096000, 16000} clock entry (REG02 = 0xC1).
//
// UNVERIFIED ON HARDWARE (2026-12-14). Waveshare's own demo runs the ES7210
// in 4-slot TDM. If `voice test` shows both channels silent, the board's mics
// are on MIC3/MIC4 and this needs the TDM variant. The mono mix below picks
// whichever of L/R carries the signal, so one dead or unpopulated input is fine.

#include "../../hal/voice_hal.h"
#include "../../chime.h"
#include "board.h"
#include <Arduino.h>
#include "esp32-hal-i2c.h"

#define I2C_PORT 0   // the Wire bus (shared with touch, PMU, ES8311, RTC)

static bool es_w(uint8_t reg, uint8_t val) {
    const uint8_t b[2] = {reg, val};
    return i2cWrite(I2C_PORT, SND_ES7210_ADDR, b, 2, 100) == ESP_OK;
}
static uint8_t es_r(uint8_t reg) {
    uint8_t v = 0;
    size_t n = 0;
    i2cWriteReadNonStop(I2C_PORT, SND_ES7210_ADDR, &reg, 1, &v, 1, 100, &n);
    return v;
}
static bool es_upd(uint8_t reg, uint8_t mask, uint8_t val) {
    return es_w(reg, (uint8_t)((es_r(reg) & ~mask) | (val & mask)));
}

// ES7210 PGA (regs 0x43..0x46, bits 3:0): codes 0..11 = 0..33 dB in 3 dB
// steps, then 12 = 34.5, 13 = 36, 14 = 37.5 dB (the top).
static uint8_t gain_code(int db) {
    if (db < 0) db = 0;
    if (db >= 37) return 14;
    if (db >= 36) return 13;
    if (db >= 34) return 12;
    return (uint8_t)(db / 3);
}

static bool mic_select_12(void) {
    bool ok = true;
    for (int i = 0; i < 4; i++) ok &= es_upd(0x43 + i, 0x10, 0x00);
    ok &= es_w(0x4B, 0xFF);
    ok &= es_w(0x4C, 0xFF);
    // MIC1
    ok &= es_upd(0x01, 0x0B, 0x00);
    ok &= es_w(0x4B, 0x00);
    ok &= es_upd(0x43, 0x10, 0x10);
    ok &= es_upd(0x43, 0x0F, gain_code(SND_MIC_GAIN_DB));
    // MIC2
    ok &= es_upd(0x01, 0x0B, 0x00);
    ok &= es_w(0x4B, 0x00);
    ok &= es_upd(0x44, 0x10, 0x10);
    ok &= es_upd(0x44, 0x0F, gain_code(SND_MIC_GAIN_DB));
    ok &= es_w(0x12, 0x00);                 // two mics: no TDM
    return ok;
}

static bool es7210_start(void) {
    bool ok = true;
    // open (slave mode)
    ok &= es_w(0x00, 0xFF);
    ok &= es_w(0x00, 0x41);
    ok &= es_w(0x01, 0x3F);
    ok &= es_w(0x09, 0x30);
    ok &= es_w(0x0A, 0x30);
    ok &= es_w(0x23, 0x2A);
    ok &= es_w(0x22, 0x0A);
    ok &= es_w(0x20, 0x0A);
    ok &= es_w(0x21, 0x2A);
    ok &= es_upd(0x08, 0x01, 0x00);         // slave: the ESP drives BCLK/WS
    ok &= es_w(0x40, 0x43);
    ok &= es_w(0x41, 0x70);
    ok &= es_w(0x42, 0x70);
    ok &= es_w(0x07, 0x20);
    ok &= es_w(0x02, 0xC1);
    ok &= mic_select_12();
    const uint8_t off_reg = es_r(0x01);
    // set_fs: 16-bit, I2S normal format
    ok &= es_w(0x11, (uint8_t)((es_r(0x11) & 0x1F) | 0x60));
    ok &= es_w(0x11, (uint8_t)(es_r(0x11) & 0xFC));
    // enable
    ok &= es_w(0x01, off_reg);
    ok &= es_w(0x06, 0x00);
    ok &= es_w(0x40, 0x43);
    ok &= es_w(0x47, 0x08);
    ok &= es_w(0x48, 0x08);
    ok &= es_w(0x49, 0x08);
    ok &= es_w(0x4A, 0x08);
    ok &= mic_select_12();
    ok &= es_w(0x40, 0x43);
    ok &= es_w(0x00, 0x71);
    ok &= es_w(0x00, 0x41);
    return ok;
}

static void es7210_stop(void) {
    es_w(0x47, 0xFF);
    es_w(0x48, 0xFF);
    es_w(0x49, 0xFF);
    es_w(0x4A, 0xFF);
    es_w(0x4B, 0xFF);
    es_w(0x4C, 0xFF);
    es_w(0x40, 0xC0);
    es_w(0x01, 0x7F);
    es_w(0x06, 0x07);
}

// ---- Mono mix ----
// The first 250 ms are averaged while both channels' peaks are measured. After
// that, if one side is more than 18 dB quieter (unpopulated input, or a
// loopback/reference channel), only the louder side is used; otherwise both
// are averaged.
enum { MIX_AVG, MIX_L, MIX_R };
static int      mix = MIX_AVG;
static bool     mix_decided = false;
static uint32_t mix_frames = 0;
static int      peak_l = 0, peak_r = 0;
static int16_t  frames[160 * 2];

bool voice_hal_available(void) { return true; }

bool voice_hal_mic_begin(uint32_t rate) {
    if (!chime_claim(rate, 3000)) return false;
    if (!es7210_start()) {
        Serial.println("voice: ES7210 not answering on I2C 0x40");
        es7210_stop();
        chime_release();
        return false;
    }
    mix = MIX_AVG;
    mix_decided = false;
    mix_frames = 0;
    peak_l = peak_r = 0;
    // Drop ~100 ms: stale DMA buffers from before the retune plus the ADC's
    // power-up thump.
    for (int i = 0; i < 10; i++) chime_read(frames, sizeof(frames));
    return true;
}

int voice_hal_mic_read(int16_t* mono, int max_samples, uint32_t timeout_ms) {
    (void)timeout_ms;   // chime_read uses the I2S timeout (1 s)
    int done = 0;
    while (done < max_samples) {
        int n = max_samples - done;
        if (n > 160) n = 160;
        const size_t got = chime_read(frames, (size_t)n * 4);
        const int nf = (int)(got / 4);
        if (nf <= 0) break;
        for (int i = 0; i < nf; i++) {
            const int16_t l = frames[2 * i], r = frames[2 * i + 1];
            if (!mix_decided) {
                const int al = l < 0 ? -l : l, ar = r < 0 ? -r : r;
                if (al > peak_l) peak_l = al;
                if (ar > peak_r) peak_r = ar;
            }
            int16_t s;
            if (mix == MIX_L)      s = l;
            else if (mix == MIX_R) s = r;
            else                   s = (int16_t)(((int32_t)l + r) / 2);
            mono[done + i] = s;
        }
        done += nf;
        if (!mix_decided && (mix_frames += (uint32_t)nf) >= 4000) {
            mix_decided = true;
            if (peak_l > 8 * peak_r)      mix = MIX_L;
            else if (peak_r > 8 * peak_l) mix = MIX_R;
            else                          mix = MIX_AVG;
            Serial.printf("voice: mic peaks L=%d R=%d -> %s\n", peak_l, peak_r,
                          mix == MIX_L ? "left only" : mix == MIX_R ? "right only" : "average");
        }
    }
    return done;
}

void voice_hal_mic_end(void) {
    es7210_stop();
    chime_release();
}

const char* voice_hal_mic_mode(int* l, int* r) {
    if (l) *l = peak_l;
    if (r) *r = peak_r;
    return mix == MIX_L ? "L" : mix == MIX_R ? "R" : "avg";
}

bool voice_hal_spk_begin(uint32_t rate) {
    if (!chime_claim(rate, 3000)) return false;
    chime_amp(true);
    delay(8);
    return true;
}

bool voice_hal_spk_write(const int16_t* mono, int n) {
    while (n > 0) {
        const int k = n > 160 ? 160 : n;
        for (int i = 0; i < k; i++) frames[2 * i] = frames[2 * i + 1] = mono[i];
        if (chime_write(frames, (size_t)k * 4) != (size_t)k * 4) return false;
        mono += k;
        n -= k;
    }
    return true;
}

void voice_hal_spk_end(void) {
    // Push ~50 ms of silence so the DMA doesn't loop the last buffer.
    memset(frames, 0, sizeof(frames));
    for (int i = 0; i < 5; i++) chime_write(frames, sizeof(frames));
    chime_amp(false);
    chime_release();
}

#include "chime.h"
#include <Arduino.h>
#include <math.h>
#include "ESP_I2S.h"
#include "es8311.h"
#include "bell_pcm.h"   // const uint8_t bell_pcm[] / bell_pcm_len — 44.1 kHz 16-bit stereo

// Shared ES8311 chime engine. See chime.h. Adapted from the original 2.16
// sound.cpp so the 2.16, 1.8 (and any future ES8311 board) share one copy of
// the codec setup, the embedded PCM, and the non-blocking playback task.

static I2SClass      i2s;
static ChimeConfig   cfg;
static bool          ready   = false;
static volatile bool playing = false;
static es8311_handle_t es_dev = nullptr;
// `playing` doubles as the bus lock (a chime or a voice stream owns I2S).
// Test-and-set under this spinlock so a chime and a claim from another task
// can't both take it.
static portMUX_TYPE  bus_mux = portMUX_INITIALIZER_UNLOCKED;
static bool          claimed = false;

static bool take_bus(void) {
    bool ok = false;
    portENTER_CRITICAL(&bus_mux);
    if (!playing) { playing = true; ok = true; }
    portEXIT_CRITICAL(&bus_mux);
    return ok;
}

static bool es8311_setup(void) {
    es8311_handle_t es = es8311_create(0, cfg.es8311_addr);   // I2C port 0 (shared Wire bus)
    if (!es) return false;
    es_dev = es;
    // mclk_inverted, sclk_inverted, mclk_from_mclk_pin, mclk_frequency, sample_frequency
    const es8311_clock_config_t clk = {
        false, false, true, cfg.sample_rate * 256, cfg.sample_rate
    };
    if (es8311_init(es, &clk, ES8311_RESOLUTION_16, ES8311_RESOLUTION_16) != ESP_OK) return false;
    es8311_sample_frequency_config(es, clk.mclk_frequency, clk.sample_frequency);
    es8311_microphone_config(es, false);
    es8311_voice_volume_set(es, cfg.volume, NULL);
    return true;
}

static void chime_task(void* arg) {
    if (cfg.amp_enable) cfg.amp_enable(true);
    delay(8);                                  // let the amp settle (avoids turn-on pop)
    i2s.write((uint8_t*)bell_pcm, bell_pcm_len);
    delay(20);
    if (cfg.amp_enable) cfg.amp_enable(false);
    playing = false;
    vTaskDelete(nullptr);
}

bool chime_init(const ChimeConfig& c) {
    cfg = c;
    if (cfg.amp_enable) cfg.amp_enable(false);   // amp off until we play

    i2s.setPins(cfg.bclk, cfg.ws, cfg.dout, cfg.din, cfg.mclk);
    if (!i2s.begin(I2S_MODE_STD, cfg.sample_rate, I2S_DATA_BIT_WIDTH_16BIT,
                   I2S_SLOT_MODE_STEREO, I2S_STD_SLOT_BOTH)) {
        Serial.println("chime: I2S init failed");
        return false;
    }
    if (!es8311_setup()) {
        Serial.println("chime: ES8311 init failed");
        return false;
    }
    ready = true;
    Serial.println("chime: ES8311 ready");
    return true;
}

void chime_play(void) {
    if (!ready || !take_bus()) return;
    if (xTaskCreatePinnedToCore(chime_task, "chime", 4096, nullptr, 1, nullptr, 0) != pdPASS)
        playing = false;   // couldn't spawn — stay silent rather than wedge the flag
}

// ---- Synthesized UI cues (see chime.h) ----

struct cue_note { uint16_t freq_hz; uint16_t ms; };

static const cue_note cue_armed[]  = { {880, 90} };
static const cue_note cue_paired[] = { {660, 70}, {988, 130} };
static const cue_note cue_hit[]    = { {1320, 35} };
static const cue_note cue_lose[]   = { {330, 90}, {220, 160} };
static const cue_note cue_bonus[]  = { {784, 60}, {988, 60}, {1319, 90} };
static const cue_note cue_chirp[]  = { {1568, 55}, {2093, 110} };
static const cue_note cue_chirp2[] = { {1568, 55}, {2093, 110}, {0, 90}, {1568, 55}, {2093, 110} };
static const cue_note cue_wake[]   = { {1760, 110}, {0, 90}, {1760, 110}, {0, 90}, {1760, 110} };
static const cue_note cue_f_poke[]   = { {988, 40}, {1319, 70} };
static const cue_note cue_f_grumpy[] = { {233, 110}, {196, 160} };
static const cue_note cue_f_giggle[] = { {1319, 45}, {0, 35}, {1568, 45}, {0, 35}, {1760, 60} };
static const cue_note cue_f_look[]   = { {1480, 25} };
static const cue_note cue_f_wobble[] = { {660, 45}, {784, 45}, {660, 45}, {784, 45} };
static const cue_note cue_f_dizzy[]  = { {1175, 70}, {988, 70}, {784, 70}, {587, 70}, {440, 130} };
static const cue_note cue_f_slide[]  = { {880, 35}, {698, 55} };
static const cue_note cue_f_sleep[]  = { {523, 120}, {392, 220} };
static const cue_note cue_f_wake[]   = { {392, 70}, {587, 110} };
#define CUE(a) cue_seq = a; cue_len = sizeof(a) / sizeof(a[0])

static const cue_note* cue_seq = nullptr;
static uint8_t         cue_len = 0;

#define CUE_AMPLITUDE 9000    // ~28% of full scale — audible, no amp strain
#define CUE_EDGE_MS   4       // attack/release ramp; without it the amp clicks

static void cue_task(void* arg) {
    if (cfg.amp_enable) cfg.amp_enable(true);
    delay(8);                                  // amp settle, same as the bell

    static int16_t frames[256 * 2];            // stereo scratch, one cue at a time
    const uint32_t edge = (uint32_t)cfg.sample_rate * CUE_EDGE_MS / 1000;

    for (uint8_t n = 0; n < cue_len; n++) {
        const uint32_t total = (uint32_t)cfg.sample_rate * cue_seq[n].ms / 1000;
        const float    step  = 2.0f * (float)M_PI * cue_seq[n].freq_hz / cfg.sample_rate;
        float          phase = 0.0f;
        for (uint32_t done = 0; done < total; ) {
            uint32_t chunk = total - done;
            if (chunk > 256) chunk = 256;
            for (uint32_t i = 0; i < chunk; i++) {
                const uint32_t pos = done + i;
                float env = 1.0f;
                if (pos < edge)                env = (float)pos / (float)edge;
                else if (total - pos < edge)   env = (float)(total - pos) / (float)edge;
                const int16_t s = (int16_t)(sinf(phase) * CUE_AMPLITUDE * env);
                phase += step;
                frames[i * 2]     = s;
                frames[i * 2 + 1] = s;
            }
            i2s.write((uint8_t*)frames, chunk * 4);   // 2 ch x 16 bit
            done += chunk;
        }
    }

    delay(20);
    if (cfg.amp_enable) cfg.amp_enable(false);
    playing = false;
    vTaskDelete(nullptr);
}

void chime_play_cue(chime_cue_t cue) {
    if (!ready || playing) return;
    switch (cue) {
    case CHIME_CUE_PAIRED:     cue_seq = cue_paired; cue_len = 2; break;
    case CHIME_CUE_GAME_HIT:   cue_seq = cue_hit;    cue_len = 1; break;
    case CHIME_CUE_GAME_LOSE:  cue_seq = cue_lose;   cue_len = 2; break;
    case CHIME_CUE_GAME_BONUS: cue_seq = cue_bonus;  cue_len = 3; break;
    case CHIME_CUE_CHIRP:      cue_seq = cue_chirp;  cue_len = 2; break;
    case CHIME_CUE_CHIRP2:     cue_seq = cue_chirp2; cue_len = 5; break;
    case CHIME_CUE_WAKE_BEEP:  cue_seq = cue_wake;   cue_len = 5; break;
    case CHIME_CUE_FACE_POKE:   CUE(cue_f_poke);   break;
    case CHIME_CUE_FACE_GRUMPY: CUE(cue_f_grumpy); break;
    case CHIME_CUE_FACE_GIGGLE: CUE(cue_f_giggle); break;
    case CHIME_CUE_FACE_LOOK:   CUE(cue_f_look);   break;
    case CHIME_CUE_FACE_WOBBLE: CUE(cue_f_wobble); break;
    case CHIME_CUE_FACE_DIZZY:  CUE(cue_f_dizzy);  break;
    case CHIME_CUE_FACE_SLIDE:  CUE(cue_f_slide);  break;
    case CHIME_CUE_FACE_SLEEP:  CUE(cue_f_sleep);  break;
    case CHIME_CUE_FACE_WAKE:   CUE(cue_f_wake);   break;
    default:                   cue_seq = cue_armed;  cue_len = 1; break;
    }
    if (!take_bus()) return;
    if (xTaskCreatePinnedToCore(cue_task, "chime_cue", 4096, nullptr, 1, nullptr, 0) != pdPASS)
        playing = false;   // couldn't spawn — stay silent rather than wedge the flag
}

void chime_tick(void) {}   // playback runs in chime_task; nothing to poll

// ---- Voice streams (see chime.h) ----

static bool set_rate(uint32_t rate) {
    if (!i2s.configureTX(rate, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO)) return false;
    if (!i2s.configureRX(rate, I2S_DATA_BIT_WIDTH_16BIT, I2S_SLOT_MODE_STEREO)) return false;
    // ESP_I2S drives MCLK at 256 x fs; the ES8311 needs its dividers to match.
    if (es_dev) es8311_sample_frequency_config(es_dev, rate * 256, rate);
    return true;
}

bool chime_claim(uint32_t rate, uint32_t wait_ms) {
    if (!ready) return false;
    const uint32_t t0 = millis();
    while (!take_bus()) {
        if (millis() - t0 >= wait_ms) return false;
        delay(20);
    }
    claimed = true;
    if (!set_rate(rate)) {
        Serial.printf("chime: I2S reconfigure to %lu Hz failed\n", (unsigned long)rate);
        set_rate(cfg.sample_rate);
        claimed = false;
        playing = false;
        return false;
    }
    i2s.setTimeout(1000);
    return true;
}

void chime_release(void) {
    if (!claimed) return;
    set_rate(cfg.sample_rate);
    claimed = false;
    playing = false;
}

size_t chime_read(void* frames, size_t bytes) {
    return claimed ? i2s.readBytes((char*)frames, bytes) : 0;
}

size_t chime_write(const void* frames, size_t bytes) {
    return claimed ? i2s.write((const uint8_t*)frames, bytes) : 0;
}

void chime_amp(bool on) {
    if (cfg.amp_enable) cfg.amp_enable(on);
}

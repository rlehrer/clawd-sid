#include "voice_hal.h"

// Boards without a voice path don't implement voice_hal_*; these weak defaults
// keep them building. A board that defines the functions overrides them.
__attribute__((weak)) bool voice_hal_available(void) { return false; }
__attribute__((weak)) bool voice_hal_mic_begin(uint32_t rate) { (void)rate; return false; }
__attribute__((weak)) int  voice_hal_mic_read(int16_t* m, int n, uint32_t t) { (void)m; (void)n; (void)t; return 0; }
__attribute__((weak)) void voice_hal_mic_end(void) {}
__attribute__((weak)) const char* voice_hal_mic_mode(int* l, int* r) { if (l) *l = 0; if (r) *r = 0; return "none"; }
__attribute__((weak)) bool voice_hal_spk_begin(uint32_t rate) { (void)rate; return false; }
__attribute__((weak)) bool voice_hal_spk_write(const int16_t* m, int n) { (void)m; (void)n; return false; }
__attribute__((weak)) void voice_hal_spk_end(void) {}

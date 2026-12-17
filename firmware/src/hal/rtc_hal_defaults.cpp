#include "rtc_hal.h"

// Boards without an RTC don't implement rtc_hal_*; these weak defaults keep
// them building. A board that defines the functions overrides them at link time.
__attribute__((weak)) bool rtc_hal_read_utc(time_t* out) { (void)out; return false; }
__attribute__((weak)) void rtc_hal_write_utc(time_t utc) { (void)utc; }

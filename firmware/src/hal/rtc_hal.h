#pragma once
#include <stdbool.h>
#include <time.h>

// Optional battery-backed wall clock (e.g. the PCF85063 on the C6 AMOLED-2.16).
// Trip Buddy uses it to keep UTC time across power loss and offline stretches
// so alarms still ring. Boards without one get the weak defaults in
// rtc_hal_defaults.cpp (read fails, write is ignored).
//
// Both functions talk I2C on the shared bus: call them from the main loop
// task only, never from a network task.

// UTC epoch seconds from the RTC. False if there is no RTC, it doesn't answer,
// or its oscillator-stop flag says the time is not trustworthy.
bool rtc_hal_read_utc(time_t* out);

// Set the RTC to the given UTC epoch (also clears the oscillator-stop flag).
void rtc_hal_write_utc(time_t utc);

#include "../../hal/rtc_hal.h"
#include "board.h"
#include <Arduino.h>
#include <Wire.h>

// PCF85063 real-time clock on the shared I2C bus (address 0x51), listed on the
// board's label and in Waveshare's 03_I2C_PCF85063 example. Plain register
// access — seven BCD time registers starting at 0x04 — instead of pulling in a
// driver class. The RTC is kept in UTC; time zones are applied at display time.
//
// Whether it keeps ticking with the USB cable out depends on the board having
// a battery (the RTC is fed from the system rail). Without one, a cold boot
// reads the oscillator-stop flag and we report "no time" until SNTP/relay.

#define PCF_REG_SECONDS 0x04

static uint8_t bcd2bin(uint8_t v) { return (v & 0x0F) + 10 * (v >> 4); }
static uint8_t bin2bcd(uint8_t v) { return (uint8_t)(((v / 10) << 4) | (v % 10)); }

// Days since 1970-01-01 for a civil date (Howard Hinnant's algorithm) — avoids
// mktime(), which would apply whatever TZ the UI last set.
static int64_t days_from_civil(int y, unsigned m, unsigned d) {
    y -= m <= 2;
    const int era = (y >= 0 ? y : y - 399) / 400;
    const unsigned yoe = (unsigned)(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return (int64_t)era * 146097 + (int64_t)doe - 719468;
}

bool rtc_hal_read_utc(time_t* out) {
    Wire.beginTransmission(PCF85063_ADDR);
    Wire.write(PCF_REG_SECONDS);
    if (Wire.endTransmission(false) != 0) return false;
    if (Wire.requestFrom((uint8_t)PCF85063_ADDR, (uint8_t)7) != 7) return false;
    uint8_t r[7];
    for (int i = 0; i < 7; i++) r[i] = Wire.read();

    if (r[0] & 0x80) return false;            // OS flag: oscillator stopped, time invalid
    const int sec  = bcd2bin(r[0] & 0x7F);
    const int min  = bcd2bin(r[1] & 0x7F);
    const int hour = bcd2bin(r[2] & 0x3F);   // 24-hour mode (power-on default)
    const int day  = bcd2bin(r[3] & 0x3F);
    const int mon  = bcd2bin(r[5] & 0x1F);
    const int year = 2000 + bcd2bin(r[6]);
    if (year < 2025 || mon < 1 || mon > 12 || day < 1 || day > 31 ||
        hour > 23 || min > 59 || sec > 59) return false;

    *out = (time_t)(days_from_civil(year, mon, day) * 86400LL + hour * 3600 + min * 60 + sec);
    return true;
}

void rtc_hal_write_utc(time_t utc) {
    struct tm t;
    gmtime_r(&utc, &t);
    Wire.beginTransmission(PCF85063_ADDR);
    Wire.write(PCF_REG_SECONDS);
    Wire.write(bin2bcd(t.tm_sec));            // writing seconds clears the OS flag
    Wire.write(bin2bcd(t.tm_min));
    Wire.write(bin2bcd(t.tm_hour));
    Wire.write(bin2bcd(t.tm_mday));
    Wire.write(bin2bcd(t.tm_wday));
    Wire.write(bin2bcd(t.tm_mon + 1));
    Wire.write(bin2bcd((t.tm_year + 1900) % 100));
    Wire.endTransmission();
}

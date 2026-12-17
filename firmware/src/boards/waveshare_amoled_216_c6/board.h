#pragma once

// Waveshare ESP32-C6-Touch-AMOLED-2.16.
//
// Despite the matching "2.16" model number, this board is hardware-
// distinct from the S3 AMOLED-2.16: it shares the CO5300 panel controller
// but uses a CST9217 touch controller and the C6 SoC's own GPIO map. There
// is no PSRAM. AXP2101 PMU and QMI8658 IMU carry over.
//
// Pin assignments verified against the official Waveshare XiaoZhi BSP at
// waveshareteam/ESP32-C6-Touch-AMOLED-2.16 (XiaoZhi config.h) and the
// ESP-IDF example user_config.h files in the same repo.

#define BOARD_NAME           "Waveshare AMOLED 2.16 (C6)"

#define LCD_WIDTH            480
#define LCD_HEIGHT           480

// ---- QSPI display pins (CO5300) ----
#define LCD_CS               15
#define LCD_SCLK             0
#define LCD_SDIO0            1
#define LCD_SDIO1            2
#define LCD_SDIO2            3
#define LCD_SDIO3            4
// LCD reset is not wired to a MCU GPIO on this board — the CO5300 relies
// on its internal power-on reset. The Arduino_GFX driver gets
// GFX_NOT_DEFINED for reset.

// ---- I2C bus (touch + PMU + IMU all share one bus) ----
#define IIC_SDA              8
#define IIC_SCL              7

// ---- Touch (CST9217 via TouchDrvCST92xx library) ----
// CST9217 is register-compatible with CST9220 in the relevant subset; the
// SensorLib CST92xx driver works against both. I2C address is the same.
#define TP_INT               5
#define TP_RST               11
#define CST9220_ADDR         0x5A

// ---- PMU ----
#define AXP2101_ADDR         0x34

// ---- RTC (PCF85063, same I2C bus) — rtc.cpp ----
#define PCF85063_ADDR        0x51

// ---- Audio: ES8311 codec + ES7210 mic ADC on the shared I2C bus ----
// Pins from Waveshare's 07_Audio_Test board_cfg ("C6_AMOLED_2_16") and the
// XiaoZhi config.h for this board. The power amp has no MCU enable line
// (AUDIO_CODEC_PA_PIN = NC there), so the chime runs with amp_enable = null.
#define SND_I2S_MCLK         19
#define SND_I2S_BCLK         20
#define SND_I2S_WS           22
#define SND_I2S_DOUT         23
#define SND_I2S_DIN          21
#define SND_ES8311_ADDR      0x18
#define SND_SAMPLE_RATE      44100
// ES7210 4-channel mic ADC (voice.cpp, Trip Buddy recording). I2S DIN = its
// SDOUT1. Address 0x40 from Waveshare's codec_bsp.h. PGA at its top, 37.5 dB
// (37 here): at the esp_codec_dev default of 30 dB, speech at arm's length
// peaked at only 230-540 on hardware. trip_agc_process() adds digital gain.
#define SND_ES7210_ADDR      0x40
#define SND_MIC_GAIN_DB      37

// ---- Buttons ----
// Three side-mounted buttons:
//   BOOT (primary) — GPIO 9, sends Space (PTT) over BLE HID
//   PWR  (cycle screens) — AXP2101 PKEY IRQ, handled in power.cpp
//   KEY  (secondary) — GPIO 10, sends Shift+Tab (mode toggle) over BLE HID
// KEY GPIO isn't documented by Waveshare; identified empirically by
// scanning unused GPIOs at boot (see git history of board_init.cpp).
#define BTN_BACK_GPIO        9
#define BTN_FWD_GPIO         10

// ---- Capability flags ----
#define BOARD_HAS_SECONDARY_BUTTON 1
// No IMU-driven rotation cycle on this board (that needs a PSRAM-sized strip
// and an accelerometer poll). What we do have is a FIXED rotation applied in
// software, so the device can stand with its buttons on top instead of on the
// left. The CO5300's MADCTL can flip axes but cannot exchange rows and
// columns, so 90° has to be a CPU remap either way.
//
//   0 = as the panel ships (buttons on the left edge)
//   1 = image 90° clockwise
//   3 = image 90° counter-clockwise  ← buttons end up on top
//
// If the picture comes out upside down relative to what you wanted, swap
// 3 and 1 here; nothing else needs to change.
#define BOARD_FIXED_ROTATION       3
#define BOARD_HAS_ROTATION         0    // no IMU auto-rotation (see above)
#define BOARD_HAS_IMU              1    // present; accel read on demand (imu_hal_read_accel)

// QMI8658 sensor axes (ax, ay, az) -> the picture's frame (+x right, +y down,
// +z out of the screen; see hal/imu_hal.h). UNVERIFIED on hardware: derived
// from the S3 2.16's rotation code (sensor +x = panel top) and the quarter turn
// of BOARD_FIXED_ROTATION 3, assuming the C6 PCB places the chip the same way.
// Check with serial `face accel` (TRIP_BUDDY.md): lying face up z ~ +1,
// standing with the buttons on top y ~ -1, right edge lowered x < 0. Swap or
// negate the expressions below until those three hold.
#define IMU_SCREEN_X  (ax)
#define IMU_SCREEN_Y  (-ay)
#define IMU_SCREEN_Z  (az)
#define BOARD_HAS_BATTERY          1
#define BOARD_HAS_IO_EXPANDER      0    // TCA9554 exists on board but only services audio

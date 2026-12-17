#pragma once
#include <stdint.h>

// Optional accelerometer-driven orientation tracker. Returns 0..3 (quarter
// turns CW from default mounting). Boards without an IMU — or boards with
// rotation intentionally disabled, like AMOLED-1.8 fixed at 0° — return 0
// from imu_hal_rotation_quadrant() and no-op on init/tick.

void    imu_hal_init(void);
void    imu_hal_tick(void);
uint8_t imu_hal_rotation_quadrant(void);

// Optional raw accelerometer for motion gestures (the Trip Buddy face).
// Units: g, in the frame of the picture as drawn: +x right, +y down, +z out
// of the screen toward the viewer. At rest the reading points UP (1 g):
// lying face up z ~ +1, face down z ~ -1, standing upright y ~ -1.
// imu_hal_accel_enable() powers the accelerometer on/off and returns false if
// the board has none; callers only read while they need it. Boards that don't
// implement these get the weak defaults in imu_hal_defaults.cpp (false).
bool imu_hal_accel_enable(bool on);
bool imu_hal_read_accel(float* x, float* y, float* z);

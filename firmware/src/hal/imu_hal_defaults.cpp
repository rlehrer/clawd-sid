#include "imu_hal.h"

// Boards that don't expose a raw accelerometer don't implement these; the
// weak defaults keep them building. A board that defines the functions
// overrides them at link time.
__attribute__((weak)) bool imu_hal_accel_enable(bool on) { (void)on; return false; }
__attribute__((weak)) bool imu_hal_read_accel(float* x, float* y, float* z) {
    (void)x; (void)y; (void)z;
    return false;
}

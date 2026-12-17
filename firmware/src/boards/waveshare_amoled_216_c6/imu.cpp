#include "../../hal/imu_hal.h"
#include "board.h"
#include <Arduino.h>
#include <Wire.h>
#include <SensorQMI8658.hpp>

// QMI8658 is populated on the 2.16 carrier PCB but rotation is disabled
// on the C6 build (BOARD_HAS_ROTATION=0), so the quadrant is always 0.
// The accelerometer is configured at boot and left off; the Trip Buddy face
// switches it on (imu_hal_accel_enable) only while it is on screen and reads
// it at ~25 Hz from the main loop, the same task that reads touch, so the
// shared I2C bus sees one 6-byte read per sample and nothing else.
//
// Axes: IMU_SCREEN_X/Y/Z in board.h map the sensor axes to the picture as
// drawn (BOARD_FIXED_ROTATION). See the note there for how to check them.

static SensorQMI8658 imu;
static bool imu_ok = false, acc_on = false;

void imu_hal_init(void) {
    if (!imu.begin(Wire, QMI8658_L_SLAVE_ADDRESS, IIC_SDA, IIC_SCL)) {
        Serial.println("QMI8658 init failed");
        return;
    }
    // +-8 g (a hard shake passes 4 g), 62.5 Hz with the low-pass at 13.37 %
    // of ODR (~8 Hz): smooth enough for 25 Hz polling, fast enough for shakes.
    imu.configAccelerometer(SensorQMI8658::ACC_RANGE_8G, SensorQMI8658::ACC_ODR_62_5Hz,
                            SensorQMI8658::LPF_MODE_3);
    imu.disableAccelerometer();
    imu_ok = true;
    Serial.println("QMI8658 init OK (rotation disabled; accel on demand)");
}

void imu_hal_tick(void) {
    // No-op — rotation is disabled.
}

uint8_t imu_hal_rotation_quadrant(void) { return 0; }

bool imu_hal_accel_enable(bool on) {
    if (!imu_ok) return false;
    if (on != acc_on) {
        if (on) imu.enableAccelerometer();
        else    imu.disableAccelerometer();
        acc_on = on;
    }
    return true;
}

bool imu_hal_read_accel(float* x, float* y, float* z) {
    if (!imu_ok || !acc_on) return false;
    float ax, ay, az;
    if (!imu.getAccelerometer(ax, ay, az)) return false;
    *x = IMU_SCREEN_X;
    *y = IMU_SCREEN_Y;
    *z = IMU_SCREEN_Z;
    return true;
}

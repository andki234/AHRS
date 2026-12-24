// SPDX-License-Identifier: GPL-3.0-or-later
// Checks of the raw sensor data, and what the instruments show.
#include <math.h>
#include <stdint.h>

#include "ahrs_view.h"
#include "imu_monitor.h"

#include "test_cases.h"

#define RATE 417.0f

static void test_stuck(void)
{
    imu_monitor_t m = {0};
    int16_t raw[6] = {1, 2, 3, 4, 5, 6};
    int first = 0;
    for (int i = 1; i <= 100 && first == 0; i++) {
        for (int k = 0; k < 5; k++) {
            raw[k] = (int16_t)(raw[k] + (i % 2 ? 1 : -1));
        }
        first = imu_monitor_stuck(&m, raw) ? i : 0; // only the last axis repeats
    }
    CHECK(first > 70 && first < 90);
    imu_monitor_restart(&m);
    CHECK(!imu_monitor_stuck(&m, raw));
}

static void test_overload(void)
{
    imu_monitor_t m = {0};
    const int16_t good[6] = {28200, 0, -28200, 31000, 0, 0}, gyro[6] = {0, -28400}, acc[6] = {0, 0, 0, 0, 0, -32768};
    CHECK(!imu_monitor_saturated(good) && imu_monitor_saturated(gyro) && imu_monitor_saturated(acc));
    for (int i = 0; i < 200; i++) {
        CHECK(!imu_monitor_stuck(&m, (const int16_t[6]){32767, (int16_t)i, (int16_t)i, (int16_t)i, (int16_t)i,
                                                        (int16_t)i})); // overloaded is not stuck
    }
}

static void test_missing_time(void)
{
    imu_monitor_t m = {0};
    float lost = 0.0f;
    for (int i = 0; i < 2000; i++) { // two samples in each poll of 4.8 ms, and a clock that is 0.5 % off
        lost += imu_monitor_missing(&m, 1.005f * 2.0f / RATE, 2, RATE, false);
    }
    CHECK(lost == 0.0f);
    for (int i = 0; i < 40; i++) {
        lost += imu_monitor_missing(&m, 0.005f, 0, RATE, false);
    }
    CHECK(lost == 0.0f); // nothing to add it to yet
    lost += imu_monitor_missing(&m, 0.005f, 1, RATE, false);
    NEAR(lost, 0.205f, 0.02f);
    CHECK(imu_monitor_missing(&m, 0.005f, 2, RATE, false) == 0.0f); // reported once
    CHECK(imu_monitor_missing(&m, 0.5f, 16, RATE, true) == 0.0f);   // the samples are still in the sensor
}

static void test_moving(void)
{
    imu_monitor_t m = {0};
    const float down[3] = {0.0f, 0.0f, -1.0f}, still[3] = {0.01f, -0.01f, 0.0f}, turn[3] = {0.0f, 0.0f, 0.1f};
    bool moving = true;
    for (int i = 0; i < 417 * 8; i++) {
        moving = imu_monitor_moving(&m, still, down, 1.0f / RATE);
    }
    CHECK(!moving && imu_monitor_moving(&m, turn, down, 1.0f / RATE));
    for (int i = 0; i < 417 * 3; i++) { // an engine: 0.1 g at 100 Hz
        const float a[3] = {0.0f, 0.0f, -1.0f + 0.14f * sinf(6.2832f * 100.0f * (float)i / RATE)};
        moving = imu_monitor_moving(&m, still, a, 1.0f / RATE);
    }
    CHECK(moving);
    NEAR(imu_monitor_vibration(&m), 0.057f, 0.01f); // per axis, and only one of three shakes
    CHECK(imu_monitor_moving(&m, (const float[3]){NAN, 0.0f, 0.0f}, down, 1.0f / RATE));
}

static void test_view(void)
{
    float roll = 0.0f, pitch = 0.0f, yaw = 0.0f;
    const float r = 0.5f * 30.0f * RAD, y = 0.5f * -90.0f * RAD;
    const float q[4] = {cosf(y) * cosf(r), cosf(y) * sinf(r), sinf(y) * sinf(r), sinf(y) * cosf(r)};
    ahrs_view_angles(q, &roll, &pitch, &yaw);
    NEAR(roll, 30.0f, 0.01f);
    NEAR(pitch, 0.0f, 0.01f);
    NEAR(yaw, 270.0f, 0.01f);
    ahrs_view_t v = {0};
    const ahrs_output_t o = {.q = {1.0f, 0.0f, 0.0f, 0.0f}, .gyro_bias = {0.0f, 0.0f, 0.02f}};
    const ahrs_imu_t m = {.dt = 1.0f / RATE, .gyro = {0.0f, 0.0f, 0.12f}, .acc = {0.0f, -0.1f, -1.0f}};
    for (int i = 0; i < 417 * 3; i++) {
        ahrs_view_update(&v, &o, &m);
    }
    NEAR(v.turn, 0.1f, 1e-3f);
    NEAR(v.slip, 0.1f, 1e-3f); // right
}

void test_monitor(void)
{
    test_stuck();
    test_overload();
    test_missing_time();
    test_moving();
    test_view();
}

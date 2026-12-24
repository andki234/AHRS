// SPDX-License-Identifier: GPL-3.0-or-later
// The engine on the board: its compass may correct the heading, but the gyro's own yaw never jumps.
#include <math.h>
#include <stdint.h>

#include "ahrs_view.h"
#include "engine_eskf.h"

#include "test_cases.h"

#define RATE 417

static float noise(float amp)
{
    static uint32_t s_x = 2463534242u;
    s_x ^= s_x << 13;
    s_x ^= s_x >> 17;
    s_x ^= s_x << 5;
    return amp * ((float)(s_x >> 16) / 32768.0f - 1.0f);
}

static float wrap180(float a)
{
    return remainderf(a, 360.0f);
}

void test_heading(void)
{
    static uint64_t s_mem[1024];
    const ahrs_engine_t *const e = &ahrs_engine_eskf;
    CHECK(e->state_size <= sizeof(s_mem));
    e->init(s_mem);
    float heading = 170.0f, before = 0.0f, gyro_before = 0.0f, jump = 0.0f, gyro_jump = 0.0f, gyro_start = 0.0f;
    bool started = false;
    float yaw = 0.0f, gyro_yaw = 0.0f;
    for (int i = 0; i < 25 * RATE; i++) { // at rest, then a slow turn to the right through half a circle
        const float rate = i > 7 * RATE ? 10.0f : 0.0f; // deg/s
        heading += rate / RATE;
        const ahrs_imu_t m = {
            .dt = 1.0f / RATE,
            .gyro = {noise(2e-3f), noise(2e-3f), rate * RAD + noise(2e-3f)},
            .acc = {noise(5e-3f), noise(5e-3f), -1.0f + noise(5e-3f)},
            .temp_c = 25.0f,
            .acc_calibrated = true,
        };
        e->imu(s_mem, &m);
        if (i % 5 == 0) {
            const float h = heading * RAD;
            const ahrs_mag_t f = {{0.16f * cosf(h) + noise(3e-3f), -0.16f * sinf(h) + noise(3e-3f),
                                   0.47f + noise(3e-3f)}};
            e->mag(s_mem, &f);
        }
        ahrs_output_t o = {0};
        e->get(s_mem, &o);
        if (o.mode != AHRS_DEGRADED) {
            continue;
        }
        float roll = 0.0f, pitch = 0.0f;
        ahrs_view_angles(o.q, &roll, &pitch, &yaw);
        gyro_yaw = yaw - o.yaw_adjust / RAD;
        if (started) {
            jump = fmaxf(jump, fabsf(wrap180(yaw - before)));
            gyro_jump = fmaxf(gyro_jump, fabsf(wrap180(gyro_yaw - gyro_before)));
        } else {
            gyro_start = gyro_yaw;
        }
        started = true;
        before = yaw;
        gyro_before = gyro_yaw;
    }
    CHECK(started && jump > 100.0f); // the first compass heading: this start is a hard case
    CHECK(gyro_jump < 0.2f);
    NEAR(wrap180(yaw - heading), 0.0f, 5.0f);
    NEAR(wrap180(gyro_yaw - gyro_start - (heading - 170.0f)), 0.0f, 3.0f);
}

// SPDX-License-Identifier: GPL-3.0-or-later
// Attitude filter: gyro integration, levelled slowly by the accelerometer.
// Plain C, no ESP-IDF includes. Axes: X forward, Y right, Z down.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    ATT_ALIGN = 0,    // waiting for one second at rest
    ATT_DEGRADED = 1, // running without GPS aiding
    ATT_FAIL = 2,     // no trustworthy sensor data
} att_mode_t;

typedef struct {
    att_mode_t mode;
    float q[4];    // body to north-east-down
    float bias[3]; // gyro bias, rad/s
    float slip;    // ball position, tan-like: + is right, 1 = 45 degrees
    float turn;    // turn rate about the vertical, rad/s, + is right
    // alignment window
    uint32_t n;
    float gsum[3], asum[3], gmin[3], gmax[3];
} att_t;

/** Restart alignment; attitude is invalid until the board has been still for one second. */
void att_reset(att_t *s);

/** Feed one sample: gyro in rad/s, specific force in g (level and at rest: 0, 0, -1), dt in s. */
void att_update(att_t *s, const float gyro[3], const float acc[3], float dt);

/** Roll (+ right), pitch (+ up) and relative yaw (0..2pi), all in rad. */
void att_euler(const att_t *s, float *roll, float *pitch, float *yaw);

#ifdef __cplusplus
}
#endif

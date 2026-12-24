// SPDX-License-Identifier: GPL-3.0-or-later
// What the instruments show, from the output of an engine. Plain C, no ESP-IDF includes.
// No function blocks. They use float: not for ISRs.
#pragma once

#include "ahrs_engine.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float slip; // ball position, + right
    float turn; // turn rate about the vertical, rad/s, + right
} ahrs_view_t; // both smoothed; all zero is the start

/** Call for every sample while the attitude is valid. */
void ahrs_view_update(ahrs_view_t *v, const ahrs_output_t *o, const ahrs_imu_t *m);

/** Roll and pitch, and yaw from 0 to 360, in degrees. */
void ahrs_view_angles(const float q[4], float *roll_deg, float *pitch_deg, float *yaw_deg);

#ifdef __cplusplus
}
#endif

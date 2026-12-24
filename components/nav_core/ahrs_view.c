// SPDX-License-Identifier: GPL-3.0-or-later
#include <math.h>

#include "ahrs_view.h"

#define RAD (3.14159265f / 180.0f)
#define TAU_S 0.3f

void ahrs_view_update(ahrs_view_t *v, const ahrs_output_t *o, const ahrs_imu_t *m)
{
    const float *q = o->q;
    const float down[3] = {
        2.0f * (q[1] * q[3] - q[0] * q[2]),
        2.0f * (q[2] * q[3] + q[0] * q[1]),
        q[0] * q[0] - q[1] * q[1] - q[2] * q[2] + q[3] * q[3],
    };
    float turn = 0.0f;
    for (int i = 0; i < 3; i++) {
        turn += (m->gyro[i] - o->gyro_bias[i]) * down[i];
    }
    const float k = m->dt / (TAU_S + m->dt);
    v->slip += k * (-m->acc[1] / fmaxf(0.3f, fabsf(m->acc[2])) - v->slip);
    v->turn += k * (turn - v->turn);
}

void ahrs_view_angles(const float q[4], float *roll_deg, float *pitch_deg, float *yaw_deg)
{
    const float down_z = q[0] * q[0] - q[1] * q[1] - q[2] * q[2] + q[3] * q[3];
    const float ahead_n = q[0] * q[0] + q[1] * q[1] - q[2] * q[2] - q[3] * q[3];
    const float yaw = atan2f(2.0f * (q[1] * q[2] + q[0] * q[3]), ahead_n) / RAD;
    *roll_deg = atan2f(2.0f * (q[2] * q[3] + q[0] * q[1]), down_z) / RAD;
    *pitch_deg = asinf(fminf(1.0f, fmaxf(-1.0f, 2.0f * (q[0] * q[2] - q[1] * q[3])))) / RAD;
    *yaw_deg = yaw < 0.0f ? yaw + 360.0f : yaw;
}

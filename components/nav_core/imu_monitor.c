// SPDX-License-Identifier: GPL-3.0-or-later
#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "imu_monitor.h"

#define STUCK_N 80        // equal values in a row on one axis; at rest the noise allows about 4
#define END_OF_SCALE 32000 // counts
#define GYRO_LIMIT 28285  // counts, 495 deg/s: the engine refuses more
#define LOST_S 0.012f     // more missing time than poll jitter can explain
#define MOVE_RATE 0.052f  // rad/s, 3 deg/s: more than the gyro's own offset, less than any handling
#define MOVE_VIB 0.03f    // g, less than a running engine

void imu_monitor_restart(imu_monitor_t *m)
{
    memset(m->same, 0, sizeof(m->same));
}

bool imu_monitor_stuck(imu_monitor_t *m, const int16_t raw[6])
{
    bool stuck = false;
    for (int i = 0; i < 6; i++) {
        const bool equal = raw[i] == m->prev[i] && abs(raw[i]) <= END_OF_SCALE; // else it is only overloaded
        m->same[i] = equal ? m->same[i] + 1 : 0;
        stuck = stuck || m->same[i] >= STUCK_N;
        m->prev[i] = raw[i];
    }
    return stuck;
}

bool imu_monitor_saturated(const int16_t raw[6])
{
    for (int i = 0; i < 6; i++) {
        if (abs(raw[i]) > (i < 3 ? GYRO_LIMIT : END_OF_SCALE)) {
            return true;
        }
    }
    return false;
}

bool imu_monitor_moving(imu_monitor_t *m, const float gyro[3], const float acc[3], float dt)
{
    float v = 0.0f;
    bool turns = false;
    for (int i = 0; i < 3; i++) {
        m->acc_slow[i] += dt / (0.05f + dt) * (acc[i] - m->acc_slow[i]);
        const float d = acc[i] - m->acc_slow[i];
        v += d * d / 3.0f;
        turns = turns || !(fabsf(gyro[i]) <= MOVE_RATE);
    }
    m->vib_var += dt / (1.0f + dt) * (v - m->vib_var);
    return turns || !(m->vib_var <= MOVE_VIB * MOVE_VIB);
}

float imu_monitor_vibration(const imu_monitor_t *m)
{
    return sqrtf(m->vib_var);
}

float imu_monitor_missing(imu_monitor_t *m, float elapsed_s, int samples, float rate_hz, bool more)
{
    m->owed_s += elapsed_s;
    float lost = 0.0f;
    if (samples > 0) {
        m->owed_s -= (float)samples / rate_hz;
        if (!more && m->owed_s > LOST_S) {
            lost = m->owed_s;
            m->owed_s = 0.0f;
        }
    }
    m->owed_s -= 0.002f * m->owed_s; // rate error and jitter must not add up
    return lost;
}

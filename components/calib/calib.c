// SPDX-License-Identifier: GPL-3.0-or-later
// Plain C, no ESP-IDF includes.
#include "calib.h"

#include <math.h>

static bool within(float v, float lo, float hi)
{
    return isfinite(v) && v >= lo && v <= hi;
}

bool calib_valid(const calib_t *c)
{
    if (c->acc_ok > 1 || c->mag_ok > 1) {
        return false;
    }
    for (int i = 0; i < 3; i++) {
        if (c->acc_ok && (!within(c->acc_offset[i], -0.15f, 0.15f) || !within(c->acc_scale[i], 0.9f, 1.1f))) {
            return false;
        }
        if (c->mag_ok && !within(c->mag_offset[i], -3.0f, 3.0f)) {
            return false;
        }
    }
    for (int i = 0; c->mag_ok && i < 9; i++) {
        const bool diagonal = i % 4 == 0;
        if (!within(c->mag_matrix[i], diagonal ? 0.5f : -0.5f, diagonal ? 2.0f : 0.5f)) {
            return false;
        }
    }
    return true;
}

void calib_acc(const calib_t *c, float a[3])
{
    for (int i = 0; c->acc_ok && i < 3; i++) {
        a[i] = (a[i] - c->acc_offset[i]) * c->acc_scale[i];
    }
}

void calib_mag(const calib_t *c, float m[3])
{
    if (!c->mag_ok) {
        return;
    }
    const float d[3] = {m[0] - c->mag_offset[0], m[1] - c->mag_offset[1], m[2] - c->mag_offset[2]};
    for (int i = 0; i < 3; i++) {
        m[i] = c->mag_matrix[3 * i] * d[0] + c->mag_matrix[3 * i + 1] * d[1] + c->mag_matrix[3 * i + 2] * d[2];
    }
}

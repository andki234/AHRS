// SPDX-License-Identifier: GPL-3.0-or-later
// Plain C, no ESP-IDF includes.
#include <math.h>
#include <string.h>

#include "calib.h"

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

static float get_f32(const uint8_t *b)
{
    const uint32_t bits = b[0] | (uint32_t)b[1] << 8 | (uint32_t)b[2] << 16 | (uint32_t)b[3] << 24;
    float v = 0.0f;
    memcpy(&v, &bits, sizeof(v));
    return v;
}

bool calib_decode(calib_t *c, const uint8_t *b, size_t len)
{
    if (len != sizeof(calib_t)) {
        return false;
    }
    calib_t t = {.acc_ok = b[0], .mag_ok = b[1]};
    b += 2;
    for (int i = 0; i < 3; i++) {
        t.acc_offset[i] = get_f32(b + 4 * i);
        t.acc_scale[i] = get_f32(b + 12 + 4 * i);
        t.mag_offset[i] = get_f32(b + 24 + 4 * i);
    }
    for (int i = 0; i < 9; i++) {
        t.mag_matrix[i] = get_f32(b + 36 + 4 * i);
    }
    if (!calib_valid(&t)) {
        return false;
    }
    *c = t;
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

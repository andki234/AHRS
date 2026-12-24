// SPDX-License-Identifier: GPL-3.0-or-later
#include <math.h>
#include <string.h>

#include "att.h"

#define DEG (3.14159265f / 180.0f)
#define ALIGN_TIME_S 1.0f
#define ALIGN_SPREAD (2.0f * DEG)   // max peak-to-peak gyro during alignment
#define ALIGN_MAX_BIAS (5.0f * DEG) // more than this is motion, not bias
#define KP 0.2f                     // levelling: 5 s time constant
#define KI 0.004f
#define BIAS_LIMIT (6.0f * DEG)
#define DISPLAY_TAU_S 0.3f

static void align_restart(att_t *s)
{
    s->n = 0;
    for (int i = 0; i < 3; i++) {
        s->gsum[i] = s->asum[i] = 0.0f;
        s->gmin[i] = 1e9f;
        s->gmax[i] = -1e9f;
    }
}

void att_reset(att_t *s)
{
    memset(s, 0, sizeof(*s));
    s->q[0] = 1.0f;
    s->mode = ATT_ALIGN;
    align_restart(s);
}

static void align_step(att_t *s, const float g[3], const float a[3], float dt)
{
    for (int i = 0; i < 3; i++) {
        s->gsum[i] += g[i];
        s->asum[i] += a[i];
        s->gmin[i] = fminf(s->gmin[i], g[i]);
        s->gmax[i] = fmaxf(s->gmax[i], g[i]);
        if (s->gmax[i] - s->gmin[i] > ALIGN_SPREAD || fabsf(g[i]) > ALIGN_MAX_BIAS) {
            align_restart(s);
            return;
        }
    }
    s->n++;
    if ((float)s->n * dt < ALIGN_TIME_S) {
        return;
    }
    const float n = (float)s->n;
    const float ax = s->asum[0] / n, ay = s->asum[1] / n, az = s->asum[2] / n;
    const float mag = sqrtf(ax * ax + ay * ay + az * az);
    if (mag < 0.9f || mag > 1.1f) {
        align_restart(s);
        return;
    }
    for (int i = 0; i < 3; i++) {
        s->bias[i] = s->gsum[i] / n;
    }
    const float r = 0.5f * atan2f(-ay, -az);
    const float p = 0.5f * atan2f(ax, sqrtf(ay * ay + az * az));
    s->q[0] = cosf(r) * cosf(p);
    s->q[1] = sinf(r) * cosf(p);
    s->q[2] = cosf(r) * sinf(p);
    s->q[3] = -sinf(r) * sinf(p);
    s->mode = ATT_DEGRADED;
}

void att_update(att_t *s, const float gyro[3], const float acc[3], float dt)
{
    for (int i = 0; i < 3; i++) {
        if (!isfinite(gyro[i]) || !isfinite(acc[i])) {
            s->mode = ATT_FAIL;
        }
    }
    if (s->mode == ATT_FAIL) {
        return;
    }
    if (s->mode == ATT_ALIGN) {
        align_step(s, gyro, acc, dt);
        return;
    }

    float *q = s->q;
    // "Down" in body axes according to the present attitude
    const float d[3] = {
        2.0f * (q[1] * q[3] - q[0] * q[2]),
        2.0f * (q[2] * q[3] + q[0] * q[1]),
        q[0] * q[0] - q[1] * q[1] - q[2] * q[2] + q[3] * q[3],
    };
    float w[3] = {0};
    for (int i = 0; i < 3; i++) {
        w[i] = gyro[i] - s->bias[i];
    }
    const float turn = w[0] * d[0] + w[1] * d[1] + w[2] * d[2];

    const float mag = sqrtf(acc[0] * acc[0] + acc[1] * acc[1] + acc[2] * acc[2]);
    // Trust the accelerometer only near 1 g: full weight within 5 %, none beyond 15 %
    const float k = fminf(1.0f, fmaxf(0.0f, (0.15f - fabsf(mag - 1.0f)) / 0.10f));
    if (k > 0.0f) {
        const float m[3] = {-acc[0] / mag, -acc[1] / mag, -acc[2] / mag};
        const float e[3] = {
            m[1] * d[2] - m[2] * d[1],
            m[2] * d[0] - m[0] * d[2],
            m[0] * d[1] - m[1] * d[0],
        };
        for (int i = 0; i < 3; i++) {
            w[i] += KP * k * e[i];
            s->bias[i] = fminf(BIAS_LIMIT, fmaxf(-BIAS_LIMIT, s->bias[i] - KI * k * e[i] * dt));
        }
    }

    // Exact rotation for a constant rate over dt
    const float wn = sqrtf(w[0] * w[0] + w[1] * w[1] + w[2] * w[2]);
    const float h = 0.5f * wn * dt;
    const float c = cosf(h);
    const float f = wn > 1e-6f ? sinf(h) / wn : 0.5f * dt;
    const float x = w[0] * f, y = w[1] * f, z = w[2] * f;
    const float a0 = q[0], a1 = q[1], a2 = q[2], a3 = q[3];
    q[0] = a0 * c - a1 * x - a2 * y - a3 * z;
    q[1] = a0 * x + a1 * c + a2 * z - a3 * y;
    q[2] = a0 * y - a1 * z + a2 * c + a3 * x;
    q[3] = a0 * z + a1 * y - a2 * x + a3 * c;
    const float inv = 1.0f / sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (int i = 0; i < 4; i++) {
        q[i] *= inv;
    }

    const float lp = dt / (DISPLAY_TAU_S + dt);
    const float slip = -acc[1] / fmaxf(0.3f, fabsf(acc[2]));
    s->slip += lp * (slip - s->slip);
    s->turn += lp * (turn - s->turn);
}

void att_euler(const att_t *s, float *roll, float *pitch, float *yaw)
{
    const float *q = s->q;
    *roll = atan2f(2.0f * (q[2] * q[3] + q[0] * q[1]), q[0] * q[0] - q[1] * q[1] - q[2] * q[2] + q[3] * q[3]);
    *pitch = asinf(fminf(1.0f, fmaxf(-1.0f, 2.0f * (q[0] * q[2] - q[1] * q[3]))));
    const float y = atan2f(2.0f * (q[1] * q[2] + q[0] * q[3]), q[0] * q[0] + q[1] * q[1] - q[2] * q[2] - q[3] * q[3]);
    *yaw = y < 0.0f ? y + 360.0f * DEG : y;
}

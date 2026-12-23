// SPDX-License-Identifier: GPL-3.0-or-later
// The simple attitude filter (att.c) behind the common engine interface.
#include "ahrs_engine.h"
#include "att.h"

#include <string.h>

static void init(void *s)
{
    att_reset(s);
}

static void imu(void *s, const ahrs_imu_t *m)
{
    att_update(s, m->gyro, m->acc, m->dt);
}

static void mag(void *s, const ahrs_mag_t *m)
{
    (void)s;
    (void)m;
}

static void gnss(void *s, const ahrs_gnss_t *m)
{
    (void)s;
    (void)m;
}

static void get(const void *s, ahrs_output_t *out)
{
    const att_t *a = s;
    memset(out, 0, sizeof(*out));
    out->mode = (ahrs_mode_t)a->mode;
    memcpy(out->q, a->q, sizeof(out->q));
    memcpy(out->gyro_bias, a->bias, sizeof(out->gyro_bias));
    out->tilt_sigma_deg = -1.0f; // this filter has no error estimate
    out->heading_sigma_deg = -1.0f;
}

const ahrs_engine_t ahrs_engine_baseline = {
    .name = "baseline",
    .state_size = sizeof(att_t),
    .init = init,
    .imu = imu,
    .mag = mag,
    .gnss = gnss,
    .get = get,
};

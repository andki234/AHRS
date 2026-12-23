// SPDX-License-Identifier: GPL-3.0-or-later
// VQF (D. Laidig, T. Seel), original source, behind the common engine interface.
// VQF is an orientation filter for gyro, accelerometer and compass. It knows neither GPS nor airspeed.
//
// Axes: VQF gives sensor -> ENU for any body axes, and wants the accelerometer to read "up" at rest,
// as ours does (level: 0, 0, -1 with Z down). Only the result is turned from ENU to NED.
#include <math.h>
#include <string.h>

#include <new>

#include "bench_env.h"
#include "vqf.hpp"

extern "C" {
#include "ahrs_engine.h"
}

namespace {

constexpr double TS = 1.0 / 417.0, TS_MAG = 1.0 / 80.0;

struct state_t {
    alignas(8) unsigned char mem[sizeof(VQF)];
    VQF *f;
    double gyr[3], acc[3];
    double still;
    bool have, mag;
};

void init_with(void *s, bool tuned)
{
    state_t *e = static_cast<state_t *>(s);
    memset(s, 0, sizeof(*e));
    VQFParams p;
    if (tuned) {
        p.tauAcc = tune("VQF_TAUACC", 25.0);
        p.tauMag = tune("VQF_TAUMAG", p.tauMag);
        p.biasSigmaInit = tune("VQF_BSI", 1.0);
        p.biasSigmaMotion = tune("VQF_BSM", 0.07);
        p.biasForgettingTime = tune("VQF_BFT", p.biasForgettingTime);
        p.biasClip = tune("VQF_CLIP", p.biasClip);
        p.restThGyr = tune("VQF_RG", p.restThGyr);
        p.restThAcc = tune("VQF_RA", p.restThAcc);
        p.motionBiasEstEnabled = tune("VQF_MB", 1) != 0;
        p.magNewMinGyr = 2.0; // deg/s; the default 20 is for human motion and an aircraft never gets there
    }
    e->f = new (e->mem) VQF(p, TS, TS, TS_MAG);
}

void init_default(void *s) { init_with(s, false); }
void init_tuned(void *s) { init_with(s, true); }

void imu(void *s, const ahrs_imu_t *m)
{
    state_t *e = static_cast<state_t *>(s);
    bool ok = isfinite(m->dt) && m->dt > 0.0f;
    for (int i = 0; i < 3; i++) {
        ok = ok && isfinite(m->gyro[i]) && isfinite(m->acc[i]);
    }
    if (ok) {
        for (int i = 0; i < 3; i++) {
            e->gyr[i] = (double)m->gyro[i];
            e->acc[i] = (double)m->acc[i] * 9.80665;
        }
        e->have = true;
    }
    if (!e->have) {
        return;
    }
    // VQF has a fixed sampling time: missing or invalid samples are filled with the last good one
    int n = isfinite(m->dt) ? (int)lround((double)m->dt / TS) : 1;
    n = n < 1 ? 1 : n > 1000 ? 1000 : n;
    while (n--) {
        e->f->update(e->gyr, e->acc);
    }
}

void mag(void *s, const ahrs_mag_t *m)
{
    state_t *e = static_cast<state_t *>(s);
    if (e->have && isfinite(m->field[0]) && isfinite(m->field[1]) && isfinite(m->field[2])) {
        const double b[3] = {(double)m->field[0], (double)m->field[1], (double)m->field[2]};
        e->f->updateMag(b);
        e->mag = true;
    }
}

void gnss(void *, const ahrs_gnss_t *) {}

void get(const void *s, ahrs_output_t *o)
{
    const state_t *e = static_cast<const state_t *>(s);
    memset(o, 0, sizeof(*o));
    o->q[0] = 1.0f;
    o->tilt_sigma_deg = o->heading_sigma_deg = o->pos_sigma_m = -1.0f; // VQF has no such number
    if (!e->have) {
        return;
    }
    o->mode = AHRS_DEGRADED; // VQF gives an attitude from the first sample and never withdraws it
    double q[4], n[4], b[3];
    e->f->getQuat9D(q); // same tilt as the 6D result
    const double r = sqrt(0.5), enu_to_ned[4] = {0.0, r, r, 0.0};
    VQF::quatMultiply(enu_to_ned, q, n);
    e->f->getBiasEstimate(b);
    for (int i = 0; i < 4; i++) {
        o->q[i] = (float)n[i];
    }
    for (int i = 0; i < 3; i++) {
        o->gyro_bias[i] = (float)b[i];
    }
    o->heading_valid = e->mag && !e->f->getMagDistDetected();
}

} // namespace

extern "C" const ahrs_engine_t ahrs_engine_vqf = {"vqf", sizeof(state_t), init_tuned, imu, mag, gnss, get};
extern "C" const ahrs_engine_t ahrs_engine_vqf_def = {"vqf_def", sizeof(state_t), init_default, imu, mag, gnss, get};

// SPDX-License-Identifier: GPL-3.0-or-later
// Error-state (multiplicative) Kalman filter: GPS-aided INS that is also a stand-alone attitude source.
//
// 21 error states, all in the navigation frame unless noted:
//   attitude 3, velocity 3, position 3, gyro bias 3 (body), accelerometer bias 3 (body),
//   horizontal wind 2, azimuth of the measured magnetic field 1 (declination plus compass error),
//   change of gyro bias with temperature 3 (body): the largest error of a flight without GPS, and it can
//   be learned while the sensor warms up at rest or with GPS.
// Convention: C_true = exp([phi]x) C_estimated, x_true = x_estimated + dx.
//
// Why wind is a state: without GPS the accelerometer cannot tell a coordinated turn from level flight.
// The filter never treats the accelerometer as "down". It keeps integrating velocity, and uses what is
// true of every aeroplane: through the air it moves along its nose, with little sideways and vertical
// speed. A tilted horizon shows up as velocity drifting out of the nose direction. In a turn the needed
// airspeed is remembered from GPS minus wind, and P carries the doubt about it into tilt_sigma_deg.
//
// The navigation frame has an ARBITRARY azimuth until GPS has proved it by comparing velocity changes.
// So an uncalibrated compass can give a poor heading at most; it can never tilt the horizon.
//
// Methods (own implementation):
//   J. Sola, "Quaternion kinematics for the error-state Kalman filter", arXiv:1711.02508, 2017.
//   P. Savage, "Strapdown inertial navigation integration algorithm design", JGCD 21(1-2), 1998
//     (coning and sculling terms).
//   G. Dissanayake et al., "The aiding of a low-cost strapdown IMU using vehicle model constraints",
//     IEEE Trans. Robotics and Automation 17(5), 2001 (motion constraints as measurements).
//   Earth rotation and Coriolis are left out: 0.004 deg/s and 0.04 deg, below this sensor's errors.
//
// This file: input, propagation, output. engine_eskf_filter.c: covariance and updates. engine_eskf_align.c: rest and
// alignment. engine_eskf_gnss.c: GPS. engine_eskf_mag.c: compass. They share engine_eskf_priv.h.
#include "engine_eskf.h"

#include "engine_eskf_priv.h"

static void init(void *ctx);
static void propagate(eskf_t *s, const float w_in[3], const float f_in[3], float dt)
{
    float th[3] = {0}, dv[3] = {0}, x[3] = {0}, y[3] = {0};
    for (int i = 0; i < 3; i++) {
        th[i] = (w_in[i] - s->bg[i] - s->tc[i] * s->dtemp) * dt;
        dv[i] = (f_in[i] - s->ba[i]) * dt;
    }
    const float w2 = (sq(th[0]) + sq(th[1]) + sq(th[2])) / dt; // integral of rate squared
    const float lp = dt / (0.5f + dt);
    s->rate = sqrtf(w2 / dt);
    for (int i = 0; i < 3; i++) {
        s->w_lp[i] += lp * (th[i] / dt - s->w_lp[i]);
        s->f_lp[i] += lp * (dv[i] / dt - s->f_lp[i]);
    }
    float rot[3] = {0}, vel[3] = {0}, z[3] = {0};
    cross(s->th_prev, th, x);
    for (int i = 0; i < 3; i++) {
        rot[i] = th[i] + x[i] * (1.0f / 12.0f); // coning
    }
    cross(th, dv, x);
    cross(s->th_prev, dv, y);
    cross(s->dv_prev, th, z);
    for (int i = 0; i < 3; i++) {
        vel[i] = dv[i] + 0.5f * x[i] + (y[i] + z[i]) * (1.0f / 12.0f); // rotation and sculling
    }
    memcpy(s->th_prev, th, sizeof(th));
    memcpy(s->dv_prev, dv, sizeof(dv));

    for (int i = 0; i < 3; i++) {
        const float d = s->C[i][0] * vel[0] + s->C[i][1] * vel[1] + s->C[i][2] * vel[2];
        const float v0 = s->v[i];
        s->v[i] = v0 + d + (i == 2 ? G0 * dt : 0.0f);
        s->p[i] += 0.5f * (v0 + s->v[i]) * dt;
        s->cf[i] += d;
        for (int j = 0; j < 3; j++) {
            s->cC[i][j] += s->C[i][j] * dt;
        }
    }
    s->cT += dt;
    s->cw2 += w2;
    float dq[4] = {0};
    q_exp(rot, dq);
    q_mul(s->q, dq, s->q);
    q_to_c(s->q, s->C);
}

static bool sample_ok(eskf_t *s, const ahrs_imu_t *m)
{
    if (!finite3(m->gyro) || !finite3(m->acc)) {
        return false;
    }
    bool ok = true;
    for (int i = 0; i < 3; i++) {
        if (fabsf(m->gyro[i]) > GYRO_SAT || fabsf(m->acc[i]) > ACC_SAT) {
            ok = false;
        }
        if (s->have_last) {
            s->same[i] = m->gyro[i] == s->last_g[i] ? s->same[i] + (s->same[i] < 60000) : 0;
            s->same[3 + i] = m->acc[i] == s->last_a[i] ? s->same[3 + i] + (s->same[3 + i] < 60000) : 0;
        }
    }
    // Real sensors always show noise in the last bits. All six frozen: quick verdict; one axis: slower,
    // because two or three equal readings in a row are normal.
    int frozen = 0;
    for (int i = 0; i < 6; i++) {
        frozen += s->same[i] >= 8;
        ok = ok && s->same[i] < 80;
    }
    if (frozen == 6 || norm3(m->acc) < 1e-3f) {
        ok = false;
    }
    return ok;
}

static void imu(void *ctx, const ahrs_imu_t *m)
{
    eskf_t *s = ctx;
    if (!isfinite(m->dt) || m->dt <= 1e-5f) {
        if (++s->bad_dt > 40) {
            eskf_fault(s);
        }
        return;
    }
    s->bad_dt = 0;
    s->unseen = 0;
    s->acc_cal = m->acc_calibrated;
    const float dt = fminf(m->dt, BRIDGE_S); // a longer gap is not bridged
    s->t_us += (uint32_t)(dt * 1e6f + 0.5f);
    s->gps_age = fminf(s->gps_age + dt, 1e6f);
    s->aid_age = fminf(s->aid_age + dt, 1e6f);
    s->mag_age = fminf(s->mag_age + dt, 1e6f);
    s->mag_t += dt;

    const bool ok = sample_ok(s, m);
    if (finite3(m->gyro) && finite3(m->acc)) {
        if (s->have_last && ok) {
            float g2 = 0.0f, a2 = 0.0f;
            for (int i = 0; i < 3; i++) {
                g2 += sq(m->gyro[i] - s->last_g[i]);
                a2 += sq(m->acc[i] - s->last_a[i]);
            }
            const float k = 0.005f; // variance per axis: sum over 3 axes, difference of 2 samples
            s->gvar += k * (fminf(g2, 1.0f) / 6.0f - s->gvar);
            s->avar += k * (fminf(a2, 4.0f) * (G0 * G0 / 6.0f) - s->avar);
        }
        memcpy(s->last_g, m->gyro, sizeof(s->last_g));
        memcpy(s->last_a, m->acc, sizeof(s->last_a));
        s->have_last = true;
    }
    if (isfinite(m->temp_c) && m->temp_c > -60.0f && m->temp_c < 125.0f) {
        s->temp = s->have_temp ? s->temp + dt / (2.0f + dt) * (m->temp_c - s->temp) : m->temp_c;
        s->have_temp = true;
        if (s->phase == PH_RUN) {
            s->dtemp = clampf(s->temp - s->temp_ref, -60.0f, 60.0f);
        }
    }

    if (m->dt > BRIDGE_S) { // too long a gap to bridge
        if (s->phase != PH_ALIGN) {
            eskf_fault(s);
        }
        s->win.n = s->half.n = 0;
        s->mo_on = false;
        return;
    }
    if (!ok) {
        s->bad_t += dt;
        s->good_t = 0.0f;
        s->win.n = s->half.n = 0;
        s->mo_on = false;
        if (s->bad_t > BRIDGE_S) {
            eskf_fault(s);
        }
        if (s->phase != PH_RUN) {
            return;
        }
        // Bridge with the last known motion and let the uncertainty say so
        float w[3] = {0}, f[3] = {0};
        for (int i = 0; i < 3; i++) {
            w[i] = s->w_lp[i] + s->bg[i] + s->tc[i] * s->dtemp;
            f[i] = s->f_lp[i] + s->ba[i];
        }
        propagate(s, w, f, dt);
        s->extra_phi += sq(12.0f * DEG + 0.5f * s->rate) * 2.0f * s->bad_t * dt; // grows as rate * time
        s->extra_v += sq(5.0f) * 2.0f * s->bad_t * dt;
    } else {
        s->good_t = fminf(s->good_t + dt, 1e3f);
        if (s->good_t > 0.05f) {
            s->bad_t = 0.0f;
        }
        if (s->phase == PH_FAULT) {
            if (s->good_t < 0.5f) {
                return;
            }
            eskf_recover(s);
        }
        if (s->phase == PH_ALIGN) {
            for (int i = 0; i < 3; i++) {
                s->mo_f[i] += m->acc[i] * G0 * dt;
                s->mo_w[i] += m->gyro[i] * dt;
                s->mo_w2 += sq(m->gyro[i]) * dt;
            }
            s->mo_t += dt;
            eskf_static_align(s, m->gyro, m->acc, dt);
            return;
        }
        const float f[3] = {m->acc[0] * G0, m->acc[1] * G0, m->acc[2] * G0};
        propagate(s, m->gyro, f, dt);
        if (m->dt > 0.02f) { // samples were lost: the rate between them is not known
            s->extra_phi += sq((12.0f * DEG + 0.5f * s->rate) * m->dt);
            s->extra_v += sq(3.0f * m->dt);
        }
        eskf_rest_check(s, m->gyro, m->acc, dt);
    }

    s->run_t = fminf(s->run_t + dt, 1e6f);
    s->rule_t += dt;
    s->tick++;
    const uint32_t k = s->tick % RULE_DIV;
    if (s->tick % COV_DIV == 0) {
        hist_t *h = &s->h[s->hn++ % HIST_N];
        memcpy(h->v, s->v, sizeof(h->v));
        memcpy(h->p, s->p, sizeof(h->p));
        h->w = s->rate;
        h->t_us = s->t_us;
        eskf_cov_predict(s);
    } else if (k == 2) { // between covariance steps, to spread the work
        const float interval = s->rule_t; // measured: a gap in the data may be part of it
        s->rule_t = 0.0f;
        eskf_cov_predict(s);
        if (!s->at_rest) {
            eskf_fuse_motion_rule(s, interval);
        }
        if (s->yoff_on && !s->yaw_gps) {
            eskf_heading_predict(s, interval);
        }
        if (s->yaw_gps && !eskf_gps_fresh(s)) {
            eskf_turn_doubt(s, interval);
        }
        const float sig = sqrtf(eskf_tilt_var(s)) / DEG;
        s->tilt_bad = s->tilt_bad ? sig > TILT_OK_DEG : sig > TILT_FAIL_DEG;
        if (s->settling) {
            s->settle_t += interval;
            if (s->settle_free) {
                if (eskf_gps_fresh(s)) {
                    s->phase = PH_ALIGN;
                    s->win.n = s->half.n = 0;
                } else if (sig < 3.0f && s->settle_t > 45.0f) {
                    s->settling = false;
                }
            } else if (sig < 2.5f && s->settle_t > 8.0f && s->nis < 3.0f) {
                s->settling = false;
                s->have_bg = true;
            } else if (s->settle_t > 60.0f || s->gps_age > 5.0f) {
                s->phase = PH_ALIGN;
                s->win.n = s->half.n = 0;
                s->mo_on = false;
            }
        }
        if (s->pos_on && s->aid_age > COAST_S) { // position is no longer used: keep its errors out of P
            s->pos_on = false;
            eskf_p_zero(s, POS, 3);
        }
        if (s->yaw_gps && s->P[PHI + 2][PHI + 2] > sq(30.0f * DEG) && !s->settling) {
            eskf_yaw_release(s);
        }
        if (!isfinite(sig) || !finite3(s->v) || !isfinite(s->q[0]) || !finite3(s->bg) || !finite3(s->ba)) {
            init(s); // nothing in here can be trusted, and one NaN left behind would stay for ever
            eskf_fault(s);
        }
    }
}

// ---------------------------------------------------------------- interface

static void init(void *ctx)
{
    eskf_t *s = ctx;
    memset(s, 0, sizeof(*s));
    s->q[0] = 1.0f;
    q_to_c(s->q, s->C);
    s->phase = PH_ALIGN;
    s->gps_age = s->aid_age = s->mag_age = 1e6f;
    s->nis = 1.0f;
    for (int i = 0; i < 3; i++) {
        s->Pb[i][i] = sq(HARD_IRON_SIGMA);
    }
}

// Wind and airspeed need turns, or a compass and GPS, seen from the air. Until then the doubt is large
static void get_air(const eskf_t *s, ahrs_output_t *out)
{
    const float a = s->P[WND][WND], b = s->P[WND + 1][WND + 1], c = s->P[WND][WND + 1];
    out->wind_ned[0] = s->wind[0];
    out->wind_ned[1] = s->wind[1];
    out->airspeed_mps = sqrtf(sq(s->v[0] - s->wind[0]) + sq(s->v[1] - s->wind[1]) + sq(s->v[2]));
    out->air_sigma_mps = sqrtf(0.5f * (a + b + sqrtf(sq(a - b) + 4.0f * c * c)) + sq(AIR_GUST));
    out->air_valid = s->flight == FL_AIR && out->mode == AHRS_INS && s->yaw_gps && out->air_sigma_mps < AIR_VALID_MPS;
}

static void get(const void *ctx, ahrs_output_t *out)
{
    const eskf_t *s = ctx;
    memset(out, 0, sizeof(*out));
    memcpy(out->q, s->q, sizeof(out->q));
    for (int i = 0; i < 3; i++) {
        out->gyro_bias[i] = s->bg[i] + s->tc[i] * s->dtemp;
    }
    out->tilt_sigma_deg = 180.0f;
    out->heading_sigma_deg = 180.0f;
    out->pos_sigma_m = 1e6f;

    const bool fresh = s->gps_age < GNSS_FRESH_S;
    if (fresh && !(s->phase == PH_RUN && s->yaw_gps && !s->settling)) {
        // No inertial position yet: pass the receiver's on
        const float t = s->gps_age + s->gps.age_s;
        out->nav_valid = true;
        out->lat_deg = s->gps.lat_deg + (double)(s->gps.vel_ned[0] * t / s->m_per_deg_n);
        out->lon_deg = s->gps.lon_deg + (double)(s->gps.vel_ned[1] * t / s->m_per_deg_e);
        out->alt_m = s->gps.alt_m - s->gps.vel_ned[2] * t;
        memcpy(out->vel_ned, s->gps.vel_ned, sizeof(out->vel_ned));
        out->pos_sigma_m = s->gps.pos_sigma_m + 2.0f * t * t;
    }
    if (s->phase == PH_FAULT || s->bad_t > 0.1f || s->unseen > 20 || !isfinite(eskf_tilt_var(s)) ||
        !isfinite(s->q[0] + s->q[1] + s->q[2] + s->q[3])) {
        out->mode = AHRS_FAIL;
        return;
    }
    if (s->phase == PH_ALIGN || s->settling) {
        out->mode = AHRS_ALIGN;
        return;
    }
    // If GPS innovations are larger than P explains, P is too small: say so
    const float k = fresh ? sqrtf(fmaxf(1.0f, 0.5f * s->nis)) : 1.0f;
    const float rules = fresh || s->at_rest ? 0.0f : sq(RULES_TILT);
    out->tilt_sigma_deg = sqrtf(eskf_tilt_var(s) * k * k + sq(SENSOR_AXES) + rules) / DEG;

    float hv = 0.0f;
    if (s->yaw_gps) {
        hv = s->P[PHI + 2][PHI + 2] + sq(SENSOR_AXES);
        if (s->pos_on && s->aid_age < COAST_S) {
            out->nav_valid = true;
            out->lat_deg = s->lat0 + (double)(s->p[0] / s->m_per_deg_n);
            out->lon_deg = s->lon0 + (double)(s->p[1] / s->m_per_deg_e);
            out->alt_m = s->alt0 - s->p[2];
            memcpy(out->vel_ned, s->v, sizeof(out->vel_ned));
            const float a = s->P[POS][POS], b = s->P[POS + 1][POS + 1], c = s->P[POS][POS + 1];
            // The receiver's own error drifts over minutes: no averaging removes it, and P cannot see it
            out->pos_sigma_m = sqrtf(0.5f * (a + b + sqrtf(sq(a - b) + 4.0f * c * c)) + sq(s->gps.pos_sigma_m));
        }
    } else {
        const bool known = s->yoff_on && isfinite(s->yoff + s->yoff_var);
        const float yoff = isfinite(s->yoff) ? s->yoff : 0.0f;
        hv = known ? s->yoff_var + s->yoff_abs + sq(DECLINATION_SIGMA) : sq(PI_F);
        const float dq[4] = {cosf(0.5f * yoff), 0.0f, 0.0f, sinf(0.5f * yoff)};
        q_mul(dq, s->q, out->q);
    }
    out->yaw_adjust = wrap_pi(s->yaw_adj);
    out->heading_sigma_deg = fminf(180.0f, sqrtf(hv) / DEG);
    out->heading_valid = out->heading_sigma_deg < HEADING_VALID_DEG &&
                         (s->yaw_gps || (s->hb_n >= 4 && eskf_tilt_var(s) < sq(2.5f * DEG)));

    if (s->tilt_bad) {
        out->mode = AHRS_FAIL;
    } else if (s->aid_age < GNSS_FRESH_S) {
        out->mode = AHRS_INS;
    } else {
        out->mode = out->nav_valid ? AHRS_COAST : AHRS_DEGRADED;
    }
    get_air(s, out);
}

const ahrs_engine_t ahrs_engine_eskf = {
    .name = "eskf",
    .state_size = sizeof(eskf_t),
    .init = init,
    .imu = imu,
    .mag = eskf_mag,
    .gnss = eskf_gnss,
    .get = get,
};

// SPDX-License-Identifier: GPL-3.0-or-later
// Part of engine_eskf.c: GPS: velocity, position and the azimuth of the navigation frame.
#include "engine_eskf_priv.h"

static void set_origin(eskf_t *s, double lat, double lon, float alt)
{
    const float la = (float)lat * DEG, sl = sinf(la), cl = fmaxf(0.01f, cosf(la));
    const float w = 1.0f - 0.00669438f * sl * sl; // WGS-84
    const float rn = 6378137.0f / sqrtf(w);
    s->lat0 = lat;
    s->lon0 = lon;
    s->alt0 = alt;
    s->m_per_deg_n = rn * (1.0f - 0.00669438f) / w * DEG;
    s->m_per_deg_e = rn * cl * DEG;
    s->have_origin = true;
}

static void gps_to_local(const eskf_t *s, const ahrs_gnss_t *m, float p[3])
{
    double dlon = m->lon_deg - s->lon0;
    if (dlon > 180.0) {
        dlon -= 360.0;
    } else if (dlon < -180.0) {
        dlon += 360.0;
    }
    p[0] = (float)(m->lat_deg - s->lat0) * s->m_per_deg_n;
    p[1] = (float)dlon * s->m_per_deg_e;
    p[2] = s->alt0 - m->alt_m;
}

// State at the time of the measurement. False if the history does not reach back that far.
static bool state_at(const eskf_t *s, float age, float v[3], float p[3], float *rate)
{
    *rate = s->rate;
    const uint32_t back = (uint32_t)(age * 1e6f);
    const uint32_t n = s->hn < HIST_N ? s->hn : HIST_N;
    float v1[3] = {0}, p1[3] = {0}, t1 = 0.0f;
    memcpy(v1, s->v, sizeof(v1));
    memcpy(p1, s->p, sizeof(p1));
    for (uint32_t k = 1; k <= n; k++) {
        const hist_t *h = &s->h[(s->hn - k) % HIST_N];
        const uint32_t d = s->t_us - h->t_us;
        if (d >= back) {
            const float t2 = (float)d * 1e-6f;
            const float a = t2 > t1 ? clampf((age - t1) / (t2 - t1), 0.0f, 1.0f) : 0.0f;
            for (int i = 0; i < 3; i++) {
                v[i] = v1[i] + a * (h->v[i] - v1[i]);
                p[i] = p1[i] + a * (h->p[i] - p1[i]);
            }
            *rate = h->w;
            return true;
        }
        memcpy(v1, h->v, sizeof(v1));
        memcpy(p1, h->p, sizeof(p1));
        t1 = (float)d * 1e-6f;
    }
    memcpy(v, v1, sizeof(v1));
    memcpy(p, p1, sizeof(p1));
    return false;
}

static void yaw_monitor_start(eskf_t *s, const float vi[3], const float vg[3], float rate)
{
    memcpy(s->ym_vi, vi, sizeof(s->ym_vi));
    memcpy(s->ym_vg, vg, sizeof(s->ym_vg));
    s->ym_t = 0.0f;
    s->ym_w = rate;
    s->ym_on = true;
}

// Frame azimuth from velocity changes. Needs an acceleration, but no assumption about slip or wind.
static void yaw_monitor(eskf_t *s, const float vi[3], const float vg[3], float rate, float interval)
{
    if (!s->ym_on) {
        yaw_monitor_start(s, vi, vg, rate);
        return;
    }
    s->ym_t += interval;
    if (s->ym_t < 1.5f) {
        return;
    }
    if (s->ym_t < 4.0f) {
        const float ix = vi[0] - s->ym_vi[0], iy = vi[1] - s->ym_vi[1];
        const float gx = vg[0] - s->ym_vg[0], gy = vg[1] - s->ym_vg[1];
        const float tilt = sq(G0 * s->ym_t) * fmaxf(sq(0.4f * DEG), 0.3f * eskf_tilt_var(s));
        const float var = 2.0f * sq(0.07f) + 0.02f + sq(LEVER_ARM) * (sq(rate) + sq(s->ym_w)) + tilt;
        // The size of the change does not depend on azimuth: if it differs, one of the two is wrong
        if (sq(sqrtf(ix * ix + iy * iy) - sqrtf(gx * gx + gy * gy)) > 25.0f * var) {
            s->ym_on = false;
            return;
        }
        const float k = 1.0f / var, keep = 1.0f - s->ym_t / 60.0f;
        s->ym_A = keep * s->ym_A + k * (ix * gx + iy * gy);
        s->ym_B = keep * s->ym_B + k * (ix * gy - iy * gx);
        s->ym_I = keep * s->ym_I + k * (ix * ix + iy * iy);
        s->ym_G = keep * s->ym_G + k * (gx * gx + gy * gy);
        s->ym_S = keep * s->ym_S + 2.0f;
        s->ym_T = keep * s->ym_T + k * tilt;
    }
    yaw_monitor_start(s, vi, vg, rate);
}

// Result of the monitor: angle to turn the frame, its sigma, and if the two velocities fit at all
static bool yaw_estimate(const eskf_t *s, float *angle, float *sigma)
{
    const float r = sqrtf(sq(s->ym_A) + sq(s->ym_B));
    if (s->ym_I < 1.0f || r < 1.0f) {
        return false;
    }
    *angle = atan2f(s->ym_B, s->ym_A);
    // The tilt error is the same in every comparison, so its part does not shrink with their number
    *sigma = sqrtf((1.0f + s->ym_T) / s->ym_I);
    const float misfit = s->ym_I + s->ym_G - 2.0f * r;
    return misfit < 3.0f * s->ym_S + 6.0f && r > 0.8f * s->ym_I && r < 1.25f * s->ym_I;
}

static void yaw_adopt(eskf_t *s, float angle, float sigma, const float vg[3], const float pg[3], float pos_sigma)
{
    eskf_rotate_frame(s, angle);
    // Present velocity: GPS plus what happened since the measurement
    eskf_p_set(s, PHI + 2, 1, sq(sigma) + sq(1.0f * DEG));
    eskf_reset_velocity(s, vg, sq(0.3f));
    eskf_reset_position(s, pg, sq(pos_sigma + 1.0f));
    s->wind[0] = s->wind[1] = 0.0f;
    eskf_p_set(s, WND, 2, sq(WIND_SIGMA));
    s->ym_A = s->ym_B = s->ym_I = s->ym_G = s->ym_S = s->ym_T = 0.0f;
    if (!s->yaw_gps && isfinite(s->yoff)) { // get() no longer adds yoff
        s->yaw_adj = wrap_pi(s->yaw_adj - s->yoff);
    }
    s->yaw_gps = true;
    s->dec_on = false;
    s->rej_v_t = s->rej_p_t = 0.0f;
}

static void free_frame_gps(eskf_t *s, const ahrs_gnss_t *m, const float vi[3], const float pg[3], float rate,
                           float interval)
{
    float vnow[3] = {0}, pnow[3] = {0};
    for (int i = 0; i < 3; i++) {
        vnow[i] = m->vel_ned[i] + (s->v[i] - vi[i]);
        pnow[i] = pg[i] + m->vel_ned[i] * m->age_s;
    }
    const float speed = eskf_gps_speed(s);
    const float rv = sq(fmaxf(m->vel_sigma_mps, 0.05f)) + sq(LEVER_ARM * rate);
    float hz[NX] = {0};
    hz[VEL + 2] = 1.0f;
    if (eskf_fuse(s, hz, vnow[2] - s->v[2], rv + 0.01f, ALL_STATES, 25.0f) > 25.0f) {
        // The only velocity that can be compared in any azimuth does not fit: use nothing of this fix.
        // If that lasts, it is ours that is wrong; start it again without a correction of the attitude.
        s->rej_v_t += interval;
        s->track_t = 0.0f;
        s->ym_on = false;
        if (s->rej_v_t > 2.0f) {
            eskf_p_set(s, VEL + 2, 1, 1.0f);
            s->v[2] = vnow[2];
            s->rej_v_t = 0.0f;
        }
        return;
    }
    s->rej_v_t = 0.0f;
    if (speed < 0.7f) { // standing: true in any azimuth
        eskf_fuse_vel_component(s, 0, 0.0f, sq(0.1f) + sq(speed));
        eskf_fuse_vel_component(s, 1, 0.0f, sq(0.1f) + sq(speed));
    }
    eskf_inject(s);
    yaw_monitor(s, vi, m->vel_ned, rate, interval);
    float a = 0.0f, sig = 0.0f;
    if (yaw_estimate(s, &a, &sig) && sig < 6.0f * DEG) {
        // GPS velocity change since the measurement must be turned as well
        const float c = cosf(a), n = sinf(a);
        const float dx = s->v[0] - vi[0], dy = s->v[1] - vi[1];
        vnow[0] = m->vel_ned[0] + c * dx - n * dy;
        vnow[1] = m->vel_ned[1] + n * dx + c * dy;
        yaw_adopt(s, a, sig, vnow, pnow, m->pos_sigma_m);
        return;
    }
    s->track_t = speed > ALIGN_MPS ? s->track_t + interval : 0.0f;
    if (s->track_t > 15.0f) {
        // Straight and steady, no acceleration to compare: take the compass, or without a good one the track, with the
        // doubt that wind gives
        a = wrap_pi(atan2f(m->vel_ned[1], m->vel_ned[0]) - atan2f(s->C[1][0], s->C[0][0]));
        sig = 40.0f * DEG;
        const float compass = sqrtf(s->yoff_var + s->yoff_abs + sq(DECLINATION_SIGMA));
        if (s->yoff_on && compass < sig) {
            a = s->yoff;
            sig = compass;
        }
        yaw_adopt(s, a, sig, m->vel_ned, pnow, m->pos_sigma_m);
        float h[NX] = {0};
        eskf_body_velocity_row(s, 1, s->v, true, h);
        eskf_fuse(s, h, 0.0f, sq(1.0f + 0.04f * speed), ALL_STATES, 0.0f);
        memset(s->dx, 0, sizeof(s->dx));
    }
}

static void aided_gps(eskf_t *s, const ahrs_gnss_t *m, const float vi[3], const float pi[3], const float pg[3],
                      float rate, float interval)
{
    const float age = m->age_s;
    // Specific force integrated over the latency: how the error of tilt entered velocity since then
    const float df[3] = {s->v[0] - vi[0], s->v[1] - vi[1], s->v[2] - vi[2] - G0 * age};
    const float acc = norm3(s->f_lp) * 0.02f; // 20 ms uncertainty of the time stamp
    const float rv = sq(fmaxf(m->vel_sigma_mps, 0.05f)) * 1.5f + 0.1f * sq(acc) + sq(LEVER_ARM * rate);
    float hv[3][NX] = {{0}}, zv[3] = {0}, e2 = 0.0f;
    for (int i = 0; i < 3; i++) {
        hv[i][VEL + i] = 1.0f;
        zv[i] = m->vel_ned[i] - vi[i];
    }
    hv[0][PHI + 1] = -df[2];
    hv[0][PHI + 2] = df[1];
    hv[1][PHI + 0] = df[2];
    hv[1][PHI + 2] = -df[0];
    hv[2][PHI + 0] = -df[1];
    hv[2][PHI + 1] = df[0];
    for (int i = 0; i < 3; i++) { // test all three before using any
        const float S = s->P[VEL + i][VEL + i] + 2.0f * (hv[i][0] * s->P[VEL + i][0] + hv[i][1] * s->P[VEL + i][1] +
                        hv[i][2] * s->P[VEL + i][2]) + rv;
        const float x = sq(zv[i]) / fmaxf(S, rv);
        e2 = fmaxf(e2, x);
    }
    s->nis += 0.05f * (fminf(e2, 50.0f) - s->nis);
    if (e2 < 25.0f) {
        for (int i = 0; i < 3; i++) {
            eskf_fuse(s, hv[i], zv[i], rv, ALL_STATES, 0.0f);
        }
        eskf_inject(s);
        s->rej_v_t = 0.0f;
        s->rej_v_set = false;
        s->aid_age = 0.0f;
    } else {
        // Refused. Two explanations: GPS velocity jumped but follows our accelerations (an offset in
        // our velocity), or our attitude is wrong. Neither may lock GPS out for ever.
        float dd = 0.0f;
        for (int i = 0; i < 3; i++) {
            dd = fmaxf(dd, fabsf(zv[i] - s->rej_dv[i]));
            s->rej_dv[i] = zv[i];
        }
        s->rej_v_t = s->rej_v_set && dd < 0.6f ? s->rej_v_t + interval : 0.3f * s->rej_v_t;
        s->rej_v_set = true;
        s->track_t += interval;
        if (s->rej_v_t > 2.0f || s->track_t > 10.0f) {
            float vnow[3] = {0};
            for (int i = 0; i < 3; i++) {
                vnow[i] = m->vel_ned[i] + s->v[i] - vi[i];
            }
            const bool steady = s->rej_v_t > 2.0f;
            eskf_reset_velocity(s, vnow, sq(steady ? 0.5f : 1.0f));
            for (int i = 0; i < 2; i++) {
                s->P[PHI + i][PHI + i] += sq((steady ? 1.0f : 6.0f) * DEG);
            }
            s->P[PHI + 2][PHI + 2] += sq((steady ? 3.0f : 15.0f) * DEG);
            s->rej_v_t = 0.0f;
            s->rej_v_set = false;
        }
    }
    if (s->rej_v_t == 0.0f) {
        s->track_t = 0.0f;
    }

    // Position: errors of a receiver are correlated over many fixes, so it gets less weight
    const float sp = fmaxf(m->pos_sigma_m, 0.5f);
    if (!s->pos_on) {
        float pnow[3] = {0};
        for (int i = 0; i < 3; i++) {
            pnow[i] = pg[i] + s->p[i] - pi[i];
        }
        eskf_reset_position(s, pnow, sq(sp) + 1.0f);
        s->rej_p_t = 0.0f;
    } else {
        e2 = 0.0f;
        for (int i = 0; i < 3; i++) {
            const float var = sq(sp) * (i == 2 ? 3.0f : 1.0f);
            e2 = fmaxf(e2, sq(pg[i] - pi[i]) / (s->P[POS + i][POS + i] + var));
        }
        if (e2 < 25.0f) {
            for (int i = 0; i < 3; i++) {
                float h[NX] = {0};
                h[POS + i] = 1.0f;
                h[VEL + i] = -age;
                // Position corrects position (and velocity through it), never the attitude: a slow
                // multipath drift must not reach the horizon. Velocity already carries that.
                eskf_fuse(s, h, pg[i] - pi[i], sq(sp) * (i == 2 ? 15.0f : 5.0f), (7u << POS), 0.0f);
            }
            eskf_inject(s);
            s->rej_p_t = 0.0f;
        } else {
            s->rej_p_t += interval;
            if (s->rej_p_t > 3.0f) {
                float pnow[3] = {0};
                for (int i = 0; i < 3; i++) {
                    pnow[i] = pg[i] + s->p[i] - pi[i];
                }
                eskf_reset_position(s, pnow, sq(sp) + 1.0f);
                s->rej_p_t = 0.0f;
            }
        }
    }

    yaw_monitor(s, vi, m->vel_ned, rate, interval);
    float a = 0.0f, sig = 0.0f;
    if (yaw_estimate(s, &a, &sig) && sig < 5.0f * DEG && fabsf(a) > 20.0f * DEG &&
        fabsf(a) > 4.0f * sqrtf(sq(sig) + s->P[PHI + 2][PHI + 2])) {
        float vnow[3] = {0}, pnow[3] = {0}; // azimuth is wrong beyond what a linear filter can mend
        for (int i = 0; i < 3; i++) {
            vnow[i] = m->vel_ned[i];
            pnow[i] = pg[i] + m->vel_ned[i] * age;
        }
        yaw_adopt(s, a, sig, vnow, pnow, sp);
        s->P[PHI][PHI] += sq(3.0f * DEG);
        s->P[PHI + 1][PHI + 1] += sq(3.0f * DEG);
    }

    const float vh = sqrtf(sq(s->v[0]) + sq(s->v[1]));
    if (s->flight == FL_AIR && vh > SLOW_MPS && s->P[WND][WND] < sq(6.0f)) {
        const float va = sqrtf(sq(s->v[0] - s->wind[0]) + sq(s->v[1] - s->wind[1]));
        s->vcruise = s->vcruise_ok ? s->vcruise + 0.004f * (va - s->vcruise) : va;
        s->vcruise_ok = true;
    }
}

// Can the aircraft have come from fix `f` to this one? Needs no attitude and no azimuth: only the size of
// the measured specific force. Wide limits, because this is against receiver faults, not against noise.
static bool fix_follows(const eskf_t *s, const fix_t *f, const ahrs_gnss_t *m, uint32_t t_us)
{
    const float dt = (float)(int32_t)(t_us - f->t_us) * 1e-6f;
    if (!f->set || dt < 0.0f || dt > 2.5f) {
        return false;
    }
    const float acc = norm3(s->f_lp) + 2.0f * G0;
    float d[3] = {0};
    for (int i = 0; i < 3; i++) {
        d[i] = m->vel_ned[i] - f->v[i];
    }
    if (norm3(d) > 1.0f + 6.0f * m->vel_sigma_mps + acc * dt + LEVER_ARM * s->rate * 2.0f) {
        return false;
    }
    const float n = (float)(m->lat_deg - f->lat) * s->m_per_deg_n - 0.5f * dt * (m->vel_ned[0] + f->v[0]);
    const float e = (float)remainder(m->lon_deg - f->lon, 360.0) * s->m_per_deg_e -
                    0.5f * dt * (m->vel_ned[1] + f->v[1]);
    return sqrtf(n * n + e * e) < 10.0f + 6.0f * m->pos_sigma_m + 0.5f * acc * sq(dt);
}

// One wrong fix must not reach any part of the engine (alignment and azimuth use differences between fixes,
// so they are more sensitive than the filter itself). A fix that does not follow the last one is held
// back. If the following ones agree with it for more than a second, the receiver means it, and we go on
// from there; the filter's own gates then deal with the jump. Without a recent fix to compare with, two
// that agree are enough.
static bool fix_believed(eskf_t *s, const ahrs_gnss_t *m)
{
    const uint32_t t_us = s->t_us - (uint32_t)(m->age_s * 1e6f);
    const fix_t now = {m->lat_deg, m->lon_deg, {m->vel_ned[0], m->vel_ned[1], m->vel_ned[2]}, t_us, true};
    if (fix_follows(s, &s->fix_ok, m, t_us)) {
        s->fix_ok = now;
        s->fix_odd.set = false;
        return true;
    }
    const bool follows = fix_follows(s, &s->fix_odd, m, t_us);
    if (!follows) {
        s->odd_t_us = t_us;
    }
    s->fix_odd = now;
    const bool recent = s->fix_ok.set && t_us - s->fix_ok.t_us < 2500000u;
    if (!follows || (recent && t_us - s->odd_t_us < 1100000u)) {
        return false;
    }
    s->fix_ok = now;
    s->fix_odd.set = false;
    s->ym_on = false; // no differences across the jump
    s->mo_on = false;
    return true;
}

void eskf_gnss(void *ctx, const ahrs_gnss_t *m)
{
    eskf_t *s = ctx;
    if (!m->valid || !isfinite(m->lat_deg) || !isfinite(m->lon_deg) || !isfinite(m->alt_m) || !finite3(m->vel_ned) ||
        !isfinite(m->pos_sigma_m) || !isfinite(m->vel_sigma_mps) || !isfinite(m->age_s) || fabs(m->lat_deg) > 89.0 ||
        fabs(m->lon_deg) > 360.0 || fabsf(m->alt_m) > 20000.0f || norm3(m->vel_ned) > 300.0f || m->pos_sigma_m < 0.0f ||
        m->pos_sigma_m > 30.0f || m->vel_sigma_mps < 0.0f || m->vel_sigma_mps > 3.0f || m->age_s < 0.0f ||
        m->age_s > 0.55f) {
        return;
    }
    s->unseen += 10;
    if (s->unseen > 150) {
        eskf_fault(s);
    }
    const bool same = m->lat_deg == s->gps.lat_deg && m->lon_deg == s->gps.lon_deg &&
                      // NOLINTNEXTLINE(bugprone-suspicious-memory-comparison): same bits = frozen
                      memcmp(m->vel_ned, s->gps.vel_ned, sizeof(m->vel_ned)) == 0;
    s->gps_same = same ? s->gps_same + (s->gps_same < 1000) : 0;
    if (s->gps_same >= 1 && norm3(m->vel_ned) > 0.5f) {
        return; // frozen receiver: an old value repeated
    }
    if (!s->have_origin) {
        set_origin(s, m->lat_deg, m->lon_deg, m->alt_m);
    }
    if (!fix_believed(s, m)) {
        return;
    }
    const float interval = clampf(s->gps_age, 0.05f, 1.0f);
    const bool gap = s->gps_age > GNSS_FRESH_S;
    s->gps = *m;
    s->gps_age = 0.0f;
    s->climb = gap ? 0.0f : s->climb + interval / (2.0f + interval) * (m->vel_ned[2] - s->climb);
    if (gap) {
        s->ym_on = false;
        s->mo_on = false;
    }
    float pg[3] = {0};
    gps_to_local(s, m, pg);
    if (fabsf(pg[0]) > 5000.0f || fabsf(pg[1]) > 5000.0f) { // keep the local plane small and float exact
        set_origin(s, m->lat_deg, m->lon_deg, m->alt_m);
        const float d[3] = {pg[0], pg[1], pg[2]};
        for (int i = 0; i < 3; i++) {
            s->p[i] -= d[i];
            for (int k = 0; k < HIST_N; k++) {
                s->h[k].p[i] -= d[i];
            }
        }
        memset(pg, 0, sizeof(pg));
    }
    if (s->phase == PH_ALIGN) {
        eskf_motion_align(s);
        return;
    }
    if (s->phase != PH_RUN) {
        return;
    }
    eskf_cov_predict(s);
    float vi[3] = {0}, pi[3] = {0}, rate = 0.0f;
    if (!state_at(s, m->age_s, vi, pi, &rate)) {
        return;
    }
    if (s->yaw_gps) {
        aided_gps(s, m, vi, pi, pg, rate, interval);
    } else {
        s->aid_age = 0.0f;
        free_frame_gps(s, m, vi, pg, rate, interval);
    }
}

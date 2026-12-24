// SPDX-License-Identifier: GPL-3.0-or-later
// Part of engine_eskf.c: rest detection, alignment at rest and in motion, and recovery after a fault.
#include "engine_eskf_priv.h"

static void win_add(win_t *w, const float g[3], const float a[3], float dt)
{
    if (w->n == 0) {
        memset(w, 0, sizeof(*w));
        memcpy(w->g0, g, sizeof(w->g0));
        memcpy(w->a0, a, sizeof(w->a0));
    }
    for (int i = 0; i < 3; i++) {
        const float x = g[i] - w->g0[i], y = a[i] - w->a0[i];
        w->g[i] += x;
        w->a[i] += y;
        w->g2 += x * x;
        w->a2 += y * y;
    }
    w->t += dt;
    w->n++;
}

// Mean values and the standard deviation (all axes together)
static void win_stats(const win_t *w, float g[3], float a[3], float *gs, float *as)
{
    const float k = 1.0f / (float)w->n;
    float vg = w->g2 * k, va = w->a2 * k;
    for (int i = 0; i < 3; i++) {
        const float x = w->g[i] * k, y = w->a[i] * k;
        vg -= x * x;
        va -= y * y;
        g[i] = w->g0[i] + x;
        a[i] = w->a0[i] + y;
    }
    *gs = sqrtf(fmaxf(0.0f, vg));
    *as = sqrtf(fmaxf(0.0f, va));
}

// Standing still, with or without a running engine: mean values over half a second stay the same for two
// seconds. In flight they never do, not even in calm air. A silent sensor needs no such proof.
static bool still_block(eskf_t *s, const float g[3], const float a[3], float gs, float as)
{
    bool same = gs < 5.0f * DEG && as < 0.5f && s->still_n > 0;
    for (int i = 0; i < 3; i++) {
        same = same && fabsf(g[i] - s->still_g[i]) < 0.04f * DEG && fabsf(a[i] - s->still_a[i]) < 0.004f;
    }
    if (!same) {
        memcpy(s->still_g, g, sizeof(s->still_g));
        memcpy(s->still_a, a, sizeof(s->still_a));
        s->still_n = 1;
        return false;
    }
    for (int i = 0; i < 3; i++) { // follow the warm-up
        s->still_g[i] += 0.1f * (g[i] - s->still_g[i]);
        s->still_a[i] += 0.1f * (a[i] - s->still_a[i]);
    }
    s->still_n += s->still_n < 1000;
    return s->still_n >= 4;
}

static void start_run(eskf_t *s)
{
    s->phase = PH_RUN;
    s->tilt_bad = false;
    s->settle_free = false;
    s->run_t = s->rule_t = 0.0f;
    s->hn = 0;
    s->cT = s->cw2 = s->extra_phi = s->extra_v = 0.0f;
    memset(s->cC, 0, sizeof(s->cC));
    memset(s->cf, 0, sizeof(s->cf));
    memset(s->dx, 0, sizeof(s->dx));
    memset(s->th_prev, 0, sizeof(s->th_prev));
    memset(s->dv_prev, 0, sizeof(s->dv_prev));
    memset(s->h, 0, sizeof(s->h));
    memset(s->P, 0, sizeof(s->P));
    s->temp_ref = s->temp_step = s->temp;
    s->dtemp = 0.0f;
    s->pos_on = false;
    s->rej_v_t = s->rej_p_t = 0.0f;
    s->nis = 1.0f;
    s->win.n = s->half.n = 0;
    s->quiet_n = 0;
    s->at_rest = false;
    s->anc_on = false;
    s->wind[0] = s->wind[1] = 0.0f;
    eskf_p_set(s, BA, 3, sq(BA_SIGMA0));
    eskf_p_set(s, WND, 2, sq(WIND_SIGMA));
    eskf_p_set(s, TC, 3, sq(BG_PER_K)); // the learned value stays, but without a claim to be right
    eskf_yaw_release(s);
}

// Known horizontal acceleration `an` (mean over a window): ties tilt and accelerometer bias together,
// so the filter knows which part of its tilt error an unknown accelerometer offset caused.
static void fuse_levelling(eskf_t *s, const float an[2], float sigma)
{
    const float f[3] = {an[0], an[1], -G0};
    for (int i = 0; i < 2; i++) {
        float h[NX] = {0};
        if (i == 0) { // (phi x f) north
            h[PHI + 1] = f[2];
            h[PHI + 2] = -f[1];
        } else {
            h[PHI + 0] = -f[2];
            h[PHI + 2] = f[0];
        }
        for (int j = 0; j < 3; j++) {
            h[BA + j] = -s->C[i][j];
        }
        eskf_fuse(s, h, 0.0f, sq(sigma), ALL_STATES, 0.0f);
    }
    memset(s->dx, 0, sizeof(s->dx));
}

bool eskf_gps_fresh(const eskf_t *s)
{
    return s->gps_age < GNSS_FRESH_S;
}

float eskf_gps_speed(const eskf_t *s)
{
    return norm3(s->gps.vel_ned);
}

// Try to align at rest. Gyro offset and a steady turn look the same to the IMU, so a large mean rate
// is believed to be an offset only when something else says that we are not turning.
void eskf_static_align(eskf_t *s, const float g[3], const float a[3], float dt)
{
    if (eskf_gps_fresh(s) && eskf_gps_speed(s) > 1.5f) {
        s->win.n = s->half.n = 0;
        return;
    }
    if (s->win.n == 0) {
        memset(s->mw0, 0, sizeof(s->mw0));
        memset(s->mw1, 0, sizeof(s->mw1));
        s->mw0_n = s->mw1_n = 0;
    }
    win_add(&s->win, g, a, dt);
    win_add(&s->block, g, a, dt);
    if (s->block.t >= 0.49f) {
        float bg[3] = {0}, ba[3] = {0}, bgs = 0.0f, bas = 0.0f;
        win_stats(&s->block, bg, ba, &bgs, &bas);
        s->block.n = 0;
        s->still = still_block(s, bg, ba, bgs, bas);
    }
    if (s->win.t >= 1.0f && s->half.n == 0) {
        s->half = s->win; // first half, to compare with the whole
    }
    if (s->win.t < 2.0f) {
        return;
    }
    float gm[3] = {0}, am[3] = {0}, g1[3] = {0}, a1[3] = {0}, gs = 0.0f, as = 0.0f, x = 0.0f, y = 0.0f;
    win_stats(&s->half, g1, a1, &x, &y);
    win_stats(&s->win, gm, am, &gs, &as);
    s->win.n = s->half.n = 0;

    const float mag = norm3(am);
    float dg = 0.0f, da = 0.0f, rate = 0.0f;
    for (int i = 0; i < 3; i++) {
        dg = fmaxf(dg, fabsf(gm[i] - g1[i]));
        da = fmaxf(da, fabsf(am[i] - a1[i]));
        rate = fmaxf(rate, fabsf(gm[i] - (s->have_bg ? s->bg[i] : 0.0f)));
    }
    if (mag < 0.93f || mag > 1.07f || gs > 3.0f * DEG || dg > 0.12f * DEG || da > 0.015f || rate > 10.0f * DEG) {
        return;
    }
    const bool silent = gs < 0.25f * DEG && as < 0.006f; // sensor noise only: never so in flight
    const bool gps_rest = eskf_gps_fresh(s);
    bool mag_still = false;
    if (s->mw0_n > 20 && s->mw1_n > 20) { // mean values about 1.5 s apart; 0.15 gauss is the horizontal field
        float d[3] = {0};
        for (int i = 0; i < 3; i++) {
            d[i] = s->mw1[i] / (float)s->mw1_n - s->mw0[i] / (float)s->mw0_n;
        }
        mag_still = norm3(d) < 0.35f * 0.15f * 1.5f * norm3(gm) && norm3(gm) > 1.4f * DEG;
    }
    const float rate_ok = s->have_bg ? 0.5f * DEG : 1.5f * DEG;
    const bool rest = silent || gps_rest || s->still;
    if (!rest || (rate > rate_ok && !silent && !gps_rest && !mag_still)) {
        return; // perhaps flying: no way to know what is level, so show nothing
    }

    float yaw = 0.0f;
    eskf_set_attitude(s, atan2f(-am[1], -am[2]), atan2f(am[0], sqrtf(sq(am[1]) + sq(am[2]))), yaw);
    memcpy(s->bg, gm, sizeof(s->bg));
    memset(s->ba, 0, sizeof(s->ba));
    memset(s->v, 0, sizeof(s->v));
    start_run(s);
    eskf_p_set(s, PHI, 2, sq(6.0f * DEG));
    eskf_p_set(s, PHI + 2, 1, sq(0.5f * DEG));
    eskf_p_set(s, BG, 3, sq(0.03f * DEG));
    eskf_p_set(s, VEL, 3, sq(silent || gps_rest ? 0.1f : 2.0f));
    s->moved = false;
    s->flight = FL_GROUND;
    const float an[2] = {0.0f, 0.0f};
    fuse_levelling(s, an, 0.002f * G0 + 0.05f * as * G0);
    s->settling = false;
    s->have_bg = true;
    s->al_load = gps_rest || !s->acc_cal || mag < 1.005f ? 0.0f : mag;
    s->al_low = 0;
}

// Rest detection while running: gives zero-velocity and zero-rate updates.
void eskf_rest_check(eskf_t *s, const float g[3], const float a[3], float dt)
{
    win_add(&s->win, g, a, dt);
    if (s->win.t < 0.5f) {
        return;
    }
    float gm[3] = {0}, am[3] = {0}, gs = 0.0f, as = 0.0f, rate = 0.0f;
    win_stats(&s->win, gm, am, &gs, &as);
    s->win.n = 0;
    for (int i = 0; i < 3; i++) {
        const float var = s->P[BG + i][BG + i] + 2.0f * s->dtemp * s->P[BG + i][TC + i] +
                          sq(s->dtemp) * s->P[TC + i][TC + i];
        rate = fmaxf(rate, fabsf(gm[i] - s->bg[i] - s->tc[i] * s->dtemp) - 3.0f * sqrtf(fmaxf(var, 0.0f)));
    }
    const bool gps = eskf_gps_fresh(s);
    // Aligned without GPS in what was an acceleration: more than 1 g then, and less when it ends
    if (gps || s->run_t > 25.0f) {
        s->al_load = 0.0f;
    }
    s->al_low = s->al_load > 0.0f && norm3(am) < s->al_load - 0.006f ? s->al_low + 1 : 0;
    if (s->al_low >= 2) {
        s->phase = PH_ALIGN;
        s->have_bg = false;
        s->still_n = 0;
        s->win.n = s->half.n = 0;
        s->mo_on = false;
        return;
    }
    const bool still = still_block(s, gm, am, gs, as);
    const bool silent = gs < 0.25f * DEG && as < 0.006f;
    for (int i = 0; i < 3; i++) {
        gm[i] -= s->bg[i] + s->tc[i] * s->dtemp;
    }
    const bool quiet = (silent || still) && rate < 0.1f * DEG && fabsf(norm3(am) - 1.0f) < 0.07f &&
                       (!gps || eskf_gps_speed(s) < 0.4f);
    // A side force in silence is a low wing on the ground, because nobody slips without a tremor
    const bool low_wing = silent && fabsf(am[1]) > LOW_WING;
    // Steady braking has constant readings too, but then our horizon and the accelerometer disagree. With a low wing
    // nobody brakes that evenly: then it is the horizon that is wrong
    float ah = 0.0f;
    for (int i = 0; i < 2; i++) {
        ah += sq(s->C[i][0] * am[0] + s->C[i][1] * am[1] + s->C[i][2] * am[2]);
    }
    const bool level = gps || low_wing || ah < sq(0.015f) + 6.0f * eskf_tilt_var(s);
    if (sq(s->v[0]) + sq(s->v[1]) > 1.0f) {
        s->moved = true;
    }
    s->quiet_n = quiet && level ? s->quiet_n + 1 : 0;
    s->at_rest = false;
    // Gliding in calm air is just as silent, for as long as the air is calm. With GPS we must also stay over one place;
    // without, ask for ten seconds once we have moved. If we may fly, silence proves nothing at all, unless a
    // wing is low.
    const bool slow = sq(s->v[0]) + sq(s->v[1]) < sq(SLOW_MPS) && s->P[VEL][VEL] + s->P[VEL + 1][VEL + 1] < sq(4.0f);
    const bool may_fly = s->flight == FL_AIR || (s->flight == FL_UNSURE && !slow);
    const uint32_t wait = gps ? (s->flight == FL_AIR ? 10u : 2u) : (s->moved || may_fly ? 20u : 2u);
    if (s->quiet_n < wait || (may_fly && !gps && !low_wing)) {
        return;
    }
    const bool landed = !gps && may_fly;
    if (landed) {
        s->flight = FL_UNSURE;
    }
    const float zero[3] = {0.0f, 0.0f, 0.0f};
    // Is zero a likely value of our velocity? Squared distance in units of its own uncertainty
    const float a11 = s->P[VEL][VEL] + 0.05f, a22 = s->P[VEL + 1][VEL + 1] + 0.05f, a12 = s->P[VEL][VEL + 1];
    const float d2 = (a22 * sq(s->v[0]) - 2.0f * a12 * s->v[0] * s->v[1] + a11 * sq(s->v[1])) /
                     fmaxf(a11 * a22 - a12 * a12, 1e-6f);
    // Rolling steadily looks like rest to the IMU. With the engine running, constant readings prove zero
    // velocity only until we have moved for the first time; after that they prove only that we do not turn.
    // If we are believed to be moving, a long silence of the sensor can still prove us wrong.
    bool stands = gps || (d2 < 6.0f && (silent || !s->moved));
    s->silent_n = silent && !stands ? s->silent_n + 1 : 0;
    if (s->silent_n >= 40 || landed) {
        eskf_reset_velocity(s, zero, 1.0f);
        stands = true;
    }
    eskf_cov_predict(s);
    if (stands) {
        s->at_rest = true;
        s->moved = false;
        if (d2 > 12.0f || sq(s->v[2]) > 12.0f * (s->P[VEL + 2][VEL + 2] + 0.05f)) {
            // Our velocity is wrong by more than it can be, so something false got in (a GPS jump). As a
            // measurement, this error would be blamed on the attitude: start velocity again instead.
            eskf_reset_velocity(s, zero, sq(0.1f));
        }
        for (int i = 0; i < 3; i++) {
            eskf_fuse_vel_component(s, i, 0.0f, sq(0.03f));
        }
    }
    for (int i = 0; i < 3; i++) {
        float h[NX] = {0};
        h[BG + i] = 1.0f;
        h[TC + i] = s->dtemp;
        eskf_fuse(s, h, gm[i], sq(silent ? 0.01f * DEG : 0.02f * DEG), ALL_STATES, 0.0f);
    }
    eskf_inject(s);
}

// Alignment in flight. The horizontal acceleration is known from GPS; the nose is taken along the
// track, with the doubt that wind causes. The result stays hidden (ALIGN) until GPS has confirmed it.
void eskf_motion_align(eskf_t *s)
{
    if (eskf_gps_speed(s) < ALIGN_MPS) {
        s->mo_on = false;
        return;
    }
    if (!s->mo_on || s->mo_t > 3.5f) {
        s->mo_on = true;
        s->mo_t = s->mo_w2 = 0.0f;
        memset(s->mo_f, 0, sizeof(s->mo_f));
        memset(s->mo_w, 0, sizeof(s->mo_w));
        memcpy(s->mo_v, s->gps.vel_ned, sizeof(s->mo_v));
        return;
    }
    if (s->mo_t < 1.9f) {
        return;
    }
    const float T = s->mo_t, *v1 = s->mo_v, *v2 = s->gps.vel_ned;
    float fb[3] = {0}, wb[3] = {0}, w2 = s->mo_w2 / T;
    for (int i = 0; i < 3; i++) {
        fb[i] = s->mo_f[i] / T;
        wb[i] = s->mo_w[i] / T;
        w2 -= sq(wb[i]);
    }
    s->mo_on = false;
    const float an[2] = {(v2[0] - v1[0]) / T, (v2[1] - v1[1]) / T};
    const float vh2 = sq(v2[0]) + sq(v2[1]);
    if (w2 > sq(5.0f * DEG) || vh2 < sq(ALIGN_MPS)) { // attitude changed too much for one mean value
        return;
    }
    const float track = atan2f(v1[1] + v2[1], v1[0] + v2[0]);
    const float ct = cosf(track), st = sinf(track);
    const float fx = ct * an[0] + st * an[1], fy = -st * an[0] + ct * an[1];
    const float fz = (v2[2] - v1[2]) / T - G0;
    const float r = sqrtf(fx * fx + fz * fz);
    const float pitch = -atan2f(fz, fx) - acosf(clampf(fb[0] / r, -1.0f, 1.0f));
    const float gz = sinf(pitch) * fx + cosf(pitch) * fz;
    const float roll = wrap_pi(atan2f(gz, fy) - atan2f(fb[2], fb[1]));
    const float misfit = fabsf(norm3(fb) - sqrtf(r * r + fy * fy));
    if (!(fabsf(pitch) <= 0.8f && fabsf(roll) <= 1.2f && misfit <= 0.1f * G0)) { // so written, NaN is refused too
        return;
    }
    const float turn = (v1[0] * v2[1] - v1[1] * v2[0]) / (vh2 * T);
    eskf_set_attitude(s, roll, pitch, atan2f(v2[1], v2[0]));
    for (int i = 0; i < 3; i++) {
        s->bg[i] = clampf(wb[i] - s->C[2][i] * turn, -10.0f * DEG, 10.0f * DEG);
    }
    memset(s->ba, 0, sizeof(s->ba));
    memcpy(s->v, v2, sizeof(s->v));
    start_run(s);
    eskf_p_set(s, PHI, 2, sq(10.0f * DEG));
    eskf_p_set(s, PHI + 2, 1, sq(40.0f * DEG));
    eskf_p_set(s, BG, 3, sq(0.7f * DEG));
    eskf_p_set(s, VEL, 3, sq(0.5f));
    float h[NX] = {0};
    eskf_body_velocity_row(s, 1, s->v, true, h);
    eskf_fuse(s, h, 0.0f, sq(1.0f + 0.04f * sqrtf(vh2)), ALL_STATES, 0.0f); // nose along track, within wind
    memset(s->dx, 0, sizeof(s->dx));
    fuse_levelling(s, an, 0.04f * G0);
    s->yaw_gps = true;
    s->settling = true;
    s->settle_t = 0.0f;
    s->have_bg = false;
}

void eskf_fault(eskf_t *s)
{
    s->phase = PH_FAULT;
    s->good_t = 0.0f;
    s->mo_on = false;
    s->win.n = s->half.n = 0;
    s->at_rest = false;
}

// After a fault. With GPS, or without a known gyro bias, start from the beginning. Otherwise nothing can
// align us in flight: go on from the last attitude with a large uncertainty, hidden until the motion
// rule or a standstill has brought it down.
void eskf_recover(eskf_t *s)
{
    s->phase = PH_ALIGN;
    if (eskf_gps_fresh(s) || !s->have_bg) {
        return;
    }
    const float dtemp = s->temp - s->temp_ref;
    for (int i = 0; i < 3; i++) {
        s->bg[i] += s->tc[i] * dtemp;
    }
    const float speed = sqrtf(sq(s->v[0] - s->wind[0]) + sq(s->v[1] - s->wind[1]));
    start_run(s);
    for (int i = 0; i < 3; i++) {
        s->v[i] = s->C[i][0] * speed;
    }
    eskf_p_set(s, PHI, 2, sq(30.0f * DEG));
    eskf_p_set(s, BG, 3, sq(0.05f * DEG));
    eskf_p_set(s, VEL, 3, sq(10.0f));
    s->settling = true;
    s->settle_free = true;
    s->settle_t = 0.0f;
}

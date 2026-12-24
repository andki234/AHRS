// SPDX-License-Identifier: GPL-3.0-or-later
// Part of engine_eskf.c: the filter itself: covariance, measurement updates and corrections of the state.
#include "engine_eskf_priv.h"

void eskf_set_attitude(eskf_t *s, float roll, float pitch, float yaw)
{
    const float cr = cosf(0.5f * roll), sr = sinf(0.5f * roll);
    const float cp = cosf(0.5f * pitch), sp = sinf(0.5f * pitch);
    const float cy = cosf(0.5f * yaw), sy = sinf(0.5f * yaw);
    s->q[0] = cr * cp * cy + sr * sp * sy;
    s->q[1] = sr * cp * cy - cr * sp * sy;
    s->q[2] = cr * sp * cy + sr * cp * sy;
    s->q[3] = cr * cp * sy - sr * sp * cy;
    q_to_c(s->q, s->C);
}

// ---------------------------------------------------------------- covariance

void eskf_p_zero(eskf_t *s, int i0, int n)
{
    for (int i = i0; i < i0 + n; i++) {
        for (int j = 0; j < NX; j++) {
            s->P[i][j] = s->P[j][i] = 0.0f;
        }
    }
}

void eskf_p_set(eskf_t *s, int i0, int n, float var)
{
    eskf_p_zero(s, i0, n);
    for (int i = i0; i < i0 + n; i++) {
        s->P[i][i] = var;
    }
}

// Keep the diagonal inside physical limits. Scaling row and column keeps the correlations, and so
// keeps the matrix positive definite.
static void p_limit(eskf_t *s)
{
    static const float lo[NX] = {1e-9f, 1e-9f, 1e-9f, 1e-6f, 1e-6f, 1e-6f, 0.0f, 0.0f, 0.0f,
                                 1e-13f, 1e-13f, 1e-13f, 1e-8f, 1e-8f, 1e-8f, 1e-4f, 1e-4f, 1e-7f,
                                 1e-15f, 1e-15f, 1e-15f};
    static const float hi[NX] = {1.0f, 1.0f, 4.0f, 1e4f, 1e4f, 1e4f, 1e8f, 1e8f, 1e8f,
                                 1.2e-2f, 1.2e-2f, 1.2e-2f, 1.0f, 1.0f, 1.0f, 400.0f, 400.0f, 4.0f,
                                 1e-6f, 1e-6f, 1e-6f};
    for (int i = 0; i < NX; i++) {
        const float d = s->P[i][i];
        if (d < lo[i]) {
            s->P[i][i] = lo[i];
        } else if (d > hi[i]) {
            const float k = sqrtf(hi[i] / d);
            for (int j = 0; j < NX; j++) {
                s->P[i][j] *= k;
                s->P[j][i] *= k;
            }
        }
    }
}

// Bring P up to the present sample: P = F P F' + Q, using the sparsity of F.
void eskf_cov_predict(eskf_t *s)
{
    const float T = s->cT;
    if (T <= 0.0f) {
        return;
    }
    float (*P)[NX] = s->P;
    const float *f = s->cf; // integral of specific force, nav axes
    for (int pass = 0; pass < 2; pass++) {
        // First pass: rows (F P). Second: columns (... F'). Order matters: each uses old values.
        for (int j = 0; j < NX; j++) {
            float x[NX] = {0};
            for (int i = 0; i < BA + 3; i++) {
                x[i] = pass ? P[j][i] : P[i][j];
            }
            for (int i = 0; i < 3; i++) { // gyro bias at the present temperature
                x[BG + i] += s->dtemp * (pass ? P[j][TC + i] : P[TC + i][j]);
            }
            float r[9] = {0};
            for (int i = 0; i < 3; i++) {
                r[PHI + i] = x[PHI + i] - (s->cC[i][0] * x[BG] + s->cC[i][1] * x[BG + 1] + s->cC[i][2] * x[BG + 2]);
                r[VEL + i] = x[VEL + i] - (s->cC[i][0] * x[BA] + s->cC[i][1] * x[BA + 1] + s->cC[i][2] * x[BA + 2]);
                r[POS + i] = x[POS + i] + T * x[VEL + i];
            }
            r[VEL + 0] += x[PHI + 1] * f[2] - x[PHI + 2] * f[1]; // phi x f
            r[VEL + 1] += x[PHI + 2] * f[0] - x[PHI + 0] * f[2];
            r[VEL + 2] += x[PHI + 0] * f[1] - x[PHI + 1] * f[0];
            const int n = s->pos_on ? 9 : 6;
            for (int i = 0; i < n; i++) {
                if (pass) {
                    P[j][i] = r[i];
                } else {
                    P[i][j] = r[i];
                }
            }
        }
    }
    const float kw = 1.0f - T / WIND_TAU;
    for (int i = WND; i < WND + 2; i++) {
        for (int j = 0; j < NX; j++) {
            P[i][j] *= kw;
            P[j][i] *= kw;
        }
        s->wind[i - WND] *= kw;
    }

    // Vibration and aliasing raise the noise density: measured from sample-to-sample differences
    const float dt = T / COV_DIV;
    const float fg2 = (sq(s->f_lp[0]) + sq(s->f_lp[1]) + sq(s->f_lp[2] + G0)) / sq(G0);
    const float qphi = (sq(GYRO_ND) + s->gvar * dt + sq(GYRO_PER_G) * fg2 * 10.0f) * T +
                       sq(GYRO_SCALE_ERR) * s->cw2 * 2.0f * GYRO_SCALE_TAU + s->extra_phi;
    const float qv = (sq(ACC_ND) + s->avar * dt) * T + s->extra_v;
    const float qbg = sq(BG_WALK) * T, qba = sq(BA_WALK) * T;
    for (int i = 0; i < 3; i++) {
        P[PHI + i][PHI + i] += qphi;
        P[VEL + i][VEL + i] += qv;
        P[BG + i][BG + i] += qbg;
        P[BA + i][BA + i] += qba;
    }
    const float dT = s->temp - s->temp_step;
    if (fabsf(dT) > 0.5f) { // in half-degree steps, because a drift adds up and noise does not
        for (int i = 0; i < 3; i++) {
            P[BG + i][BG + i] += sq(dT) * sq(0.3f * BG_PER_K); // what a straight line leaves over
            P[BA + i][BA + i] += sq(dT) * 3.0f * sq(BA_PER_K);
        }
        s->temp_step = s->temp;
    }
    P[WND][WND] += 2.0f * sq(WIND_SIGMA) / WIND_TAU * T;
    P[WND + 1][WND + 1] += 2.0f * sq(WIND_SIGMA) / WIND_TAU * T;
    P[DEC][DEC] += sq(0.05f * DEG) * T;

    for (int i = 0; i < NX; i++) {
        for (int j = i + 1; j < NX; j++) {
            P[i][j] = P[j][i] = 0.5f * (P[i][j] + P[j][i]);
        }
    }
    p_limit(s);
    memset(s->cC, 0, sizeof(s->cC));
    memset(s->cf, 0, sizeof(s->cf));
    s->cT = s->cw2 = s->extra_phi = s->extra_v = 0.0f;
}

// One scalar measurement z = h dx + noise. States outside `mask` are considered but not corrected.
// The covariance formula holds for any gain (Joseph form written out), so masking stays consistent.
// Returns the squared normalised innovation; nothing is changed if it is above `gate`.
float eskf_fuse(eskf_t *s, const float h[NX], float z, float var, uint32_t mask, float gate)
{
    float ph[NX] = {0}, k[NX] = {0};
    float (*P)[NX] = s->P;
    float hdx = 0.0f;
    for (int j = 0; j < NX; j++) {
        if (h[j] != 0.0f) {
            const float hj = h[j];
            for (int i = 0; i < NX; i++) {
                ph[i] += P[j][i] * hj;
            }
            hdx += hj * s->dx[j];
        }
    }
    float S = var;
    for (int j = 0; j < NX; j++) {
        S += h[j] * ph[j];
    }
    if (!(S > 0.0f) || !isfinite(S) || !isfinite(z)) {
        return 1e9f;
    }
    const float r = z - hdx;
    const float e2 = r * r / S;
    if (gate > 0.0f && e2 > gate) {
        return e2;
    }
    const float si = 1.0f / S;
    for (int i = 0; i < NX; i++) {
        k[i] = (mask >> i) & 1u ? ph[i] * si : 0.0f;
        s->dx[i] += k[i] * r;
    }
    for (int i = 0; i < NX; i++) {
        const float ki = k[i], pi = ph[i] - S * k[i];
        for (int j = i; j < NX; j++) {
            P[i][j] -= ki * ph[j] + pi * k[j];
            P[j][i] = P[i][j];
        }
    }
    return e2;
}

// Move the accumulated error state into the nominal state.
void eskf_inject(eskf_t *s)
{
    float dq[4] = {0};
    float *d = s->dx;
    q_exp(&d[PHI], dq);
    q_mul(dq, s->q, s->q);
    q_to_c(s->q, s->C);
    for (int i = 0; i < 3; i++) {
        s->v[i] += d[VEL + i];
        s->p[i] += d[POS + i];
        s->bg[i] = clampf(s->bg[i] + d[BG + i], -12.0f * DEG, 12.0f * DEG);
        s->ba[i] = clampf(s->ba[i] + d[BA + i], -0.07f * G0, 0.07f * G0);
        s->ym_vi[i] += d[VEL + i];
        s->tc[i] = clampf(s->tc[i] + d[TC + i], -0.05f * DEG, 0.05f * DEG);
    }
    // The compass compares attitudes some time apart. Turning both by the same correction leaves the
    // rotation between them as the gyro measured it.
    for (int j = 0; j < 3; j++) {
        const float a[3] = {s->anc_C[0][j], s->anc_C[1][j], s->anc_C[2][j]};
        float o[3] = {0};
        cross(&d[PHI], a, o);
        for (int i = 0; i < 3; i++) {
            s->anc_C[i][j] += o[i];
        }
    }
    if (!s->yaw_gps) {
        s->yoff = wrap_pi(s->yoff - d[PHI + 2]);
    } else {
        s->yaw_adj = wrap_pi(s->yaw_adj + d[PHI + 2]);
    }
    s->wind[0] += d[WND];
    s->wind[1] += d[WND + 1];
    s->dec = wrap_pi(s->dec + d[DEC]);
    for (int k = 0; k < HIST_N; k++) {
        for (int i = 0; i < 3; i++) {
            s->h[k].v[i] += d[VEL + i];
            s->h[k].p[i] += d[POS + i];
        }
    }
    memset(d, 0, sizeof(s->dx));
    p_limit(s);
}

// Turn the whole navigation frame by `a` about down. Free of any effect on tilt.
void eskf_rotate_frame(eskf_t *s, float a)
{
    static const int pairs[4] = {PHI, VEL, POS, WND};
    const float c = cosf(a), n = sinf(a);
    const float dq[4] = {cosf(0.5f * a), 0.0f, 0.0f, sinf(0.5f * a)};
    q_mul(dq, s->q, s->q);
    q_to_c(s->q, s->C);
    float *vec[3] = {s->v, s->p, s->wind};
    for (int i = 0; i < 3; i++) {
        const float x = vec[i][0], y = vec[i][1];
        vec[i][0] = c * x - n * y;
        vec[i][1] = n * x + c * y;
    }
    for (int k = 0; k < HIST_N; k++) {
        float *hv = s->h[k].v, *hp = s->h[k].p;
        const float x = hv[0], y = hv[1], u = hp[0], w = hp[1];
        hv[0] = c * x - n * y;
        hv[1] = n * x + c * y;
        hp[0] = c * u - n * w;
        hp[1] = n * u + c * w;
    }
    for (int k = 0; k < 4; k++) {
        const int i = pairs[k];
        for (int j = 0; j < NX; j++) {
            const float x = s->P[i][j], y = s->P[i + 1][j];
            s->P[i][j] = c * x - n * y;
            s->P[i + 1][j] = n * x + c * y;
        }
        for (int j = 0; j < NX; j++) {
            const float x = s->P[j][i], y = s->P[j][i + 1];
            s->P[j][i] = c * x - n * y;
            s->P[j][i + 1] = n * x + c * y;
        }
    }
    s->yaw_adj = wrap_pi(s->yaw_adj + a);
    s->ym_on = false;
    s->anc_on = false;
}

// ---------------------------------------------------------------- measurements

float eskf_tilt_var(const eskf_t *s)
{
    // Larger eigenvalue of the horizontal 2x2 block: the worst direction
    const float a = s->P[0][0], b = s->P[1][1], c = s->P[0][1];
    return 0.5f * (a + b + sqrtf(sq(a - b) + 4.0f * c * c));
}

// Rows of "velocity through the air in body axes" (or over the ground: with_wind false)
void eskf_body_velocity_row(const eskf_t *s, int axis, const float u[3], bool with_wind, float h[NX])
{
    memset(h, 0, NX * sizeof(float));
    const float c[3] = {s->C[0][axis], s->C[1][axis], s->C[2][axis]};
    cross(c, u, &h[PHI]);
    for (int i = 0; i < 3; i++) {
        h[VEL + i] = c[i];
    }
    if (with_wind) {
        h[WND] = -c[0];
        h[WND + 1] = -c[1];
    }
}

// What a statement about our speed may correct. After GPS is lost it must not turn the heading that GPS gave: the wind
// is not measured any more, and in a long turn the small errors of the speed all pull the same way. (Without a heading
// from GPS, eskf_inject() keeps them apart.)
static uint32_t speed_mask(const eskf_t *s)
{
    const bool lost = s->yaw_gps && s->gps_age >= GNSS_FRESH_S;
    return lost ? ALL_STATES & ~((1u << (PHI + 2)) | (1u << DEC)) : ALL_STATES;
}

// A rule that is true on average: a quantity with this mean, spread and correlation time. Repeated use
// is weakened by correlation time / interval, so the information in total is right. But whatever the
// filter has forgotten, the spread itself always holds: the variance is brought back to it.
static void fuse_rule(eskf_t *s, const float h[NX], float z, float sigma, float tau, float interval)
{
    float pu = 0.0f;
    for (int i = 0; i < NX; i++) {
        if (h[i] != 0.0f) {
            for (int j = 0; j < NX; j++) {
                pu += h[i] * s->P[i][j] * h[j];
            }
        }
    }
    const float s2 = sigma * sigma;
    float var = s2 * 2.0f * tau / interval;
    if (pu > 1.001f * s2) {
        var = fminf(var, s2 * pu / (pu - s2));
    }
    eskf_fuse(s, h, z, var, speed_mask(s), 0.0f);
}

// Is it proved that we fly? Back to FL_GROUND only by standing still, see eskf_rest_check().
static void flight_state(eskf_t *s, float interval)
{
    const bool gps = s->gps_age < GNSS_FRESH_S;
    const float climb = gps ? fabsf(s->climb) : fabsf(s->v[2]) - 3.0f * sqrtf(s->P[VEL + 2][VEL + 2]);
    s->climb_t = climb > CLIMB_MPS ? s->climb_t + interval : 0.0f;
    const float bank = s->C[2][1]; // sine of the bank, seen from the body
    const bool balanced = fabsf(bank) > TURN_BANK && fabsf(s->f_lp[1]) < TURN_SIDE * G0 * fabsf(bank) &&
                          eskf_tilt_var(s) < sq(4.0f * DEG);
    s->turn_t = balanced ? s->turn_t + interval : 0.0f;
    s->hover_t = gps && norm3(s->gps.vel_ned) < HOVER_MPS ? s->hover_t + interval : 0.0f;
    if (s->at_rest) {
        s->flight = FL_GROUND;
    } else if (s->climb_t > CLIMB_S || s->turn_t > TURN_S) {
        s->flight = FL_AIR;
    } else if (s->flight == FL_GROUND || s->hover_t > HOVER_S) {
        s->flight = FL_UNSURE; // it moves, or an aircraft that flew has almost stopped
    }
}

// The aeroplane moves along its nose, at a usual airspeed.
void eskf_fuse_motion_rule(eskf_t *s, float interval)
{
    const float n = norm3(s->f_lp) / G0;
    if (n > 2.5f || n < 0.3f) {
        return;
    }
    const bool gps = s->gps_age < GNSS_FRESH_S;
    const float wu[3] = {s->v[0] - s->wind[0], s->v[1] - s->wind[1], s->v[2]};
    float h[NX] = {0};
    flight_state(s, interval);
    const bool air = s->flight == FL_AIR, ground = s->flight == FL_GROUND;
    const float u[3] = {ground ? s->v[0] : wu[0], ground ? s->v[1] : wu[1], s->v[2]};
    float ub[3] = {0};
    for (int i = 0; i < 3; i++) {
        ub[i] = s->C[0][i] * u[0] + s->C[1][i] * u[1] + s->C[2][i] * u[2];
    }
    // The doubt of each rule grows with speed. Our own speed can be far too low, so its uncertainty counts as speed
    const float speed = sqrtf(sq(norm3(u)) + s->P[VEL][VEL] + s->P[VEL + 1][VEL + 1]);
    // Side force shows a slip and its direction: 0.01 to 0.03 g per degree, depending on aeroplane and speed. On the
    // ground it shows a low wing and says nothing about the motion. If we do not know which, both must fit
    const float side = ground ? 0.0f : s->f_lp[1] / G0;
    const float spread_y = 0.025f + (air ? 0.7f : 1.7f) * fabsf(side);
    const float drift = air || ground ? 0.0f : sqrtf(sq(s->wind[0]) + sq(s->wind[1]));
    eskf_body_velocity_row(s, 1, u, !ground, h);
    fuse_rule(s, h, (air ? -speed * side : 0.0f) - ub[1], 0.5f + drift + speed * spread_y, 8.0f, interval);

    // With GPS the vertical rule would only pull pitch towards the flight path, wrong by the angle of
    // attack. Without GPS it is needed, with that angle as learned: it goes with lift / speed squared.
    if (gps && s->yaw_gps) {
        if (air && speed > SLOW_MPS && fabsf(n - 1.0f) < 0.15f && eskf_tilt_var(s) < sq(1.5f * DEG)) {
            const float k = ub[2] * speed / n;
            s->aoa_n += s->aoa_n < 1000;
            s->aoa += (k - s->aoa) * fmaxf(interval / 60.0f, 1.0f / (float)s->aoa_n);
        }
    } else {
        const bool known = s->aoa_n > 60;
        const float wz = known && air ? s->aoa * n / speed : 0.0f;
        eskf_body_velocity_row(s, 2, u, !ground, h);
        const float spread = (known ? 0.02f : 0.05f) + 0.06f * fabsf(n - 1.0f);
        fuse_rule(s, h, wz - ub[2], 0.5f + speed * spread, 60.0f, interval);
        // Only the usual airspeed keeps the forward velocity, and so the pitch, bounded
        float mean = ground ? 0.0f : 0.5f * USUAL_MPS, sig = ground ? USUAL_SIGMA : USUAL_SIGMA + 0.25f * USUAL_MPS;
        if (air) {
            // The pilot may have changed the speed since GPS was lost
            const float known_sig = 0.05f * s->vcruise + 8.0f, old = 1.0f - expf(-s->aid_age / USUAL_TAU);
            mean = s->vcruise_ok ? s->vcruise + old * (USUAL_MPS - s->vcruise) : USUAL_MPS;
            sig = s->vcruise_ok ? sqrtf(sq(known_sig) + old * (sq(USUAL_SIGMA) - sq(known_sig))) : USUAL_SIGMA;
        }
        eskf_body_velocity_row(s, 0, u, !ground, h);
        // Nothing flies backwards: then the filter is wrong and the rule gets its full weight
        fuse_rule(s, h, mean - ub[0], sig, !ground && ub[0] < 0.0f ? 0.5f * interval : 60.0f, interval);
    }
    eskf_inject(s);
}

void eskf_fuse_vel_component(eskf_t *s, int i, float z, float var)
{
    float h[NX] = {0};
    h[VEL + i] = 1.0f;
    eskf_fuse(s, h, z - s->v[i], var, speed_mask(s), 0.0f);
}

void eskf_reset_velocity(eskf_t *s, const float v[3], float var)
{
    for (int i = 0; i < 3; i++) {
        const float d = v[i] - s->v[i];
        s->v[i] = v[i];
        for (int k = 0; k < HIST_N; k++) {
            s->h[k].v[i] += d;
        }
    }
    eskf_p_set(s, VEL, 3, var);
    s->ym_on = false;
}

void eskf_reset_position(eskf_t *s, const float p[3], float var)
{
    for (int i = 0; i < 3; i++) {
        const float d = p[i] - s->p[i];
        s->p[i] = p[i];
        for (int k = 0; k < HIST_N; k++) {
            s->h[k].p[i] += d;
        }
    }
    eskf_p_set(s, POS, 3, var);
    s->pos_on = true;
}

// Give the azimuth of the frame up. Heading then comes from the compass only, tilt is unaffected.
void eskf_yaw_release(eskf_t *s)
{
    if (s->yaw_gps && isfinite(s->yoff)) { // get() adds yoff again
        s->yaw_adj = wrap_pi(s->yaw_adj + s->yoff);
    }
    s->yaw_gps = false;
    s->ym_on = false;
    s->ym_A = s->ym_B = s->ym_I = s->ym_G = s->ym_S = s->ym_T = 0.0f;
    s->track_t = 0.0f;
    eskf_p_set(s, PHI + 2, 1, sq(0.5f * DEG));
    eskf_p_set(s, DEC, 1, sq(DECLINATION_SIGMA));
    s->dec_on = false;
    s->yoff_on = false;
}

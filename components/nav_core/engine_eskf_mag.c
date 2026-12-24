// SPDX-License-Identifier: GPL-3.0-or-later
// Part of engine_eskf.c: compass: heading, its slow drift, and the offset of the compass.
#include "engine_eskf_priv.h"

// Variance of the gyro bias at the present temperature, about the down axis
static float down_bias_var(const eskf_t *s)
{
    float var = 0.0f;
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            var += s->C[2][i] * s->C[2][j] * (s->P[BG + i][BG + j] + 2.0f * s->dtemp * s->P[BG + i][TC + j] +
                                              sq(s->dtemp) * s->P[TC + i][TC + j]);
        }
    }
    return fmaxf(var, 0.0f);
}

static void drift_restart(eskf_t *s)
{
    s->ydrift = s->ydrift_cov = 0.0f;
    s->ydrift_var = down_bias_var(s);
}

// The frame turns with the gyro bias about down. That is an error in one direction, not noise, so its rate is
// estimated too. Runs by time, not by compass messages: without a compass the doubt must grow as well.
void eskf_heading_predict(eskf_t *s, float dt)
{
    if (!isfinite(s->yoff + s->yoff_var + s->ydrift + s->ydrift_var + s->ydrift_cov)) {
        s->yoff = s->yoff_var = s->ydrift = s->ydrift_var = s->ydrift_cov = s->yaw_adj = 0.0f;
        s->yoff_on = false; // the horizon is not affected: only learn the heading again
        return;
    }
    if (s->at_rest) { // the gyro bias itself is measured now
        drift_restart(s);
    }
    s->yoff = wrap_pi(s->yoff + s->ydrift * dt);
    s->yaw_adj = wrap_pi(s->yaw_adj + s->ydrift * dt);
    s->yoff_var += sq(0.02f * DEG) * dt + 2.0f * s->ydrift_cov * dt + s->ydrift_var * sq(dt);
    s->ydrift_cov += s->ydrift_var * dt;
    s->ydrift_var += sq(2.0f * BG_WALK) * dt;
    // Gyro scale error adds up in one direction through a turn
    s->yoff_var = sq(sqrtf(fmaxf(s->yoff_var, 0.0f)) + GYRO_SCALE_YAW * s->rate * dt);
}

// The same scale error when the azimuth came from GPS and GPS is lost. The noise in P grows with the square root of
// time only, so after many circles it would claim far too much.
void eskf_turn_doubt(eskf_t *s, float dt)
{
    const float sigma = sqrtf(fmaxf(s->P[PHI + 2][PHI + 2], 0.0f));
    s->P[PHI + 2][PHI + 2] = sq(sigma + GYRO_SCALE_YAW * s->rate * dt);
}

// ---------------------------------------------------------------- magnetometer

// The compass is not what it was: nothing learned about its offset counts any more
static void mag_forget(eskf_t *s)
{
    memset(s->hb, 0, sizeof(s->hb));
    memset(s->Pb, 0, sizeof(s->Pb));
    for (int i = 0; i < 3; i++) {
        s->Pb[i][i] = sq(HARD_IRON_SIGMA);
    }
    s->field_ok = false;
    s->hb_n = 0;
    s->anc_on = false;
    s->mag_rej_t = 0.0f;
    s->odd_t = 0.0f;
}

// It has disagreed for too long. The gyro keeps the heading, but nobody can say any more which of them is right
static void mag_give_up(eskf_t *s)
{
    mag_forget(s);
    s->dec_on = false; // our azimuth stays
    s->yoff_var += sq(MAG_AGAIN_SIGMA);
    s->yoff_abs += sq(MAG_AGAIN_SIGMA);
}

// The gyro is right for a minute, and the compass must turn as it says. If not, something magnetic came or went.
// The offset of the compass hardly matters for a small turn, so this sees far less than the heading itself could.
static bool mag_follows(const eskf_t *s, const float m[3], const float R[3][3])
{
    float miss = 0.0f, turned = 0.0f;
    for (int i = 0; i < 3; i++) {
        float x = m[i], own = 0.0f;
        for (int j = 0; j < 3; j++) {
            const float h = (i == j ? 1.0f : 0.0f) - R[i][j];
            x -= R[i][j] * s->anc_m[j] + h * s->hb[j];
            own += sq(h) * s->Pb[j][j];
            turned += sq(h);
        }
        miss = fmaxf(miss, fabsf(x) - 3.0f * sqrtf(own));
    }
    return miss < 0.02f + 0.06f * sqrtf(turned);
}

// Compass offset from turning alone (gyro against field): m2 - R m1 = (I - R) b.
static void mag_offset_step(eskf_t *s, const float m[3])
{
    s->anc_t += 0.1f;
    for (int i = 0; i < 3; i++) {
        s->Pb[i][i] += sq(0.0005f) * 0.1f;
    }
    if (s->anc_on) {
        float R[3][3] = {0}, tr = 0.0f;
        for (int i = 0; i < 3; i++) {
            for (int j = 0; j < 3; j++) {
                R[i][j] = s->C[0][i] * s->anc_C[0][j] + s->C[1][i] * s->anc_C[1][j] + s->C[2][i] * s->anc_C[2][j];
            }
            tr += R[i][i];
        }
        if (!mag_follows(s, m, R)) {
            s->odd_t += 0.1f;
            if (s->odd_t > MAG_ODD_S) {
                mag_give_up(s);
            }
            return; // the anchor stays: it is from before the change
        }
        s->odd_t = 0.0f;
        if (tr > 1.0f + 2.0f * 0.77f && s->anc_t < 60.0f) { // turned less than 40 degrees
            return;
        }
        if (s->anc_t < 60.0f) {
            for (int i = 0; i < 3; i++) {
                float h[3] = {0}, ph[3] = {0}, z = m[i];
                for (int j = 0; j < 3; j++) {
                    h[j] = (i == j ? 1.0f : 0.0f) - R[i][j];
                    z -= R[i][j] * s->anc_m[j] + h[j] * s->hb[j];
                }
                float S = sq(0.03f);
                for (int j = 0; j < 3; j++) {
                    ph[j] = s->Pb[j][0] * h[0] + s->Pb[j][1] * h[1] + s->Pb[j][2] * h[2];
                    S += h[j] * ph[j];
                }
                if (z * z > 9.0f * S) { // disturbed, or the offset changed: learn again
                    mag_give_up(s);
                    return;
                }
                for (int j = 0; j < 3; j++) {
                    s->hb[j] += ph[j] / S * z;
                }
                for (int j = 0; j < 3; j++) {
                    for (int k = 0; k < 3; k++) {
                        s->Pb[j][k] -= ph[j] * ph[k] / S;
                    }
                }
                for (int j = 0; j < 3; j++) {
                    s->Pb[j][j] = fmaxf(s->Pb[j][j], sq(0.015f)); // iron that bends the field looks like an offset too
                }
            }
            s->hb_n += s->hb_n < 1000;
        }
    }
    s->anc_on = true;
    s->anc_t = 0.0f;
    memcpy(s->anc_m, m, sizeof(s->anc_m));
    memcpy(s->anc_C, s->C, sizeof(s->anc_C));
}

static void mag_heading_step(eskf_t *s, const float m[3], float interval)
{
    float c[3] = {0}, n[3] = {0};
    for (int i = 0; i < 3; i++) {
        c[i] = m[i] - s->hb[i];
    }
    for (int i = 0; i < 3; i++) {
        n[i] = s->C[i][0] * c[0] + s->C[i][1] * c[1] + s->C[i][2] * c[2];
    }
    const float F = norm3(c), hor = sqrtf(n[0] * n[0] + n[1] * n[1]);
    if (F < 0.2f || F > 0.7f || hor < 0.08f) { // no such field on Earth, or too steep to use
        s->mag_rej_t += interval;
        return;
    }
    if (!s->field_ok) {
        s->field = F;
        s->dip_down = n[2];
        s->field_ok = true;
    }
    // Uncertainty from the offset, across the horizontal field
    const float e[3] = {-n[1] / hor, n[0] / hor, 0.0f};
    float eb[3] = {0}, var = 0.0f;
    for (int i = 0; i < 3; i++) {
        eb[i] = s->C[0][i] * e[0] + s->C[1][i] * e[1];
    }
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            var += eb[i] * s->Pb[i][j] * eb[j];
        }
    }
    var = var / sq(hor) + sq(3.0f * DEG) + eskf_tilt_var(s) * sq(n[2] / hor);
    const float fdev = fabsf(F - s->field) + fabsf(n[2] - s->dip_down);
    const float ftol = 0.05f + 2.0f * sqrtf(s->Pb[0][0] + s->Pb[1][1] + s->Pb[2][2]);
    const float az = atan2f(n[1], n[0]);
    bool ok = fdev < ftol;
    const float k = ok ? 0.05f : 0.002f; // slow, so that a passing disturbance is refused
    s->field += k * (F - s->field);
    s->dip_down += k * (n[2] - s->dip_down);

    const float r_corr = 2.0f * 20.0f / interval; // errors last for about 20 s
    if (s->yaw_gps) {
        if (ok && !s->dec_on) {
            // First use: the azimuth of the field in this frame is learned, fully tied to frame azimuth
            eskf_p_zero(s, DEC, 1);
            for (int j = 0; j < NX; j++) {
                s->P[DEC][j] = s->P[j][DEC] = s->P[PHI + 2][j];
            }
            s->P[DEC][DEC] = s->P[PHI + 2][PHI + 2] + var;
            s->dec = az;
            s->dec_on = true;
            float h[NX] = {0};
            h[DEC] = 1.0f; // declination is small where people fly: weak, but helps a poor start
            eskf_fuse(s, h, -s->dec, var + sq(DECLINATION_SIGMA), (1u << DEC) | (1u << (PHI + 2)), 9.0f);
            eskf_inject(s);
            return;
        }
        if (ok) {
            float h[NX] = {0};
            h[DEC] = 1.0f;
            h[PHI + 2] = -1.0f;
            const float z = wrap_pi(az - s->dec);
            const float lim = 9.0f * (s->P[DEC][DEC] + s->P[PHI + 2][PHI + 2] - 2.0f * s->P[DEC][PHI + 2] + var);
            ok = z * z < lim;
            if (ok) {
                eskf_fuse(s, h, z, var * r_corr, (1u << DEC) | (1u << (PHI + 2)), 0.0f);
                eskf_inject(s);
            }
        }
        s->mag_rej_t = ok ? 0.0f : s->mag_rej_t + interval;
        if (s->mag_rej_t > 30.0f) { // the compass changed for good: learn it again, keep our azimuth
            s->dec_on = false;
            mag_forget(s);
        }
        return;
    }

    // Azimuth of the frame is not known: hold the compass result beside the filter
    const float z = wrap_pi(-az - s->yoff);
    // A much better measurement replaces the old value, but only if the two agree
    const bool agrees = z * z < 9.0f * (s->yoff_var + s->yoff_abs + var);
    if (ok && (!s->yoff_on || (var < 0.5f * s->yoff_abs && agrees))) {
        s->yoff = -az;
        s->yaw_adj = wrap_pi(s->yaw_adj + z);
        s->yoff_var = var;
        s->yoff_abs = var;
        s->yoff_on = true;
        if (s->ydrift_var > 0.0f) {
            s->ydrift_cov = 0.0f; // a new heading does not make the learned drift wrong
        } else {
            drift_restart(s);
        }
        s->mag_rej_t = 0.0f;
        return;
    }
    ok = ok && z * z < 9.0f * (s->yoff_var + var);
    if (ok) {
        const float k = 1.0f / (s->yoff_var + var * r_corr), g = s->yoff_var * k, gd = s->ydrift_cov * k;
        s->yoff = wrap_pi(s->yoff + g * z);
        s->yaw_adj = wrap_pi(s->yaw_adj + g * z);
        s->ydrift = clampf(s->ydrift + gd * z, -0.3f * DEG, 0.3f * DEG);
        s->ydrift_var -= gd * s->ydrift_cov;
        s->ydrift_cov *= 1.0f - g;
        s->yoff_var *= 1.0f - g;
        s->yoff_abs = fminf(s->yoff_abs, var); // after a new start the old heading keeps its worth
        s->mag_rej_t = 0.0f;
    } else {
        s->mag_rej_t += interval;
        if (s->mag_rej_t > 30.0f) {
            mag_give_up(s);
        }
    }
}

void eskf_mag(void *ctx, const ahrs_mag_t *m)
{
    eskf_t *s = ctx;
    if (!finite3(m->field) || norm3(m->field) > 3.0f || norm3(m->field) < 0.01f) {
        return;
    }
    if (++s->unseen > 150) {
        eskf_fault(s);
    }
    // NOLINTNEXTLINE(bugprone-suspicious-memory-comparison): same bits = frozen
    s->m_same = memcmp(m->field, s->m_last, sizeof(m->field)) == 0 ? s->m_same + (s->m_same < 60000) : 0;
    memcpy(s->m_last, m->field, sizeof(s->m_last));
    if (s->m_same > 20) { // frozen
        return;
    }
    s->mag_age = 0.0f;
    for (int i = 0; i < 3; i++) {
        s->ms[i] += m->field[i];
        if (s->phase == PH_ALIGN && s->win.t < 0.5f) {
            s->mw0[i] += m->field[i];
        } else if (s->phase == PH_ALIGN && s->win.t > 1.5f) {
            s->mw1[i] += m->field[i];
        }
    }
    if (s->phase == PH_ALIGN) {
        s->mw0_n += s->win.t < 0.5f;
        s->mw1_n += s->win.t > 1.5f;
    }
    s->ms_n++;
    if (s->mag_t < 0.1f) {
        return;
    }
    float a[3] = {0};
    for (int i = 0; i < 3; i++) {
        a[i] = s->ms[i] / (float)s->ms_n;
        s->ms[i] = 0.0f;
    }
    const bool usable = s->ms_n >= 2 && s->mag_t < 0.5f;
    s->ms_n = 0;
    s->mag_t = 0.0f;
    if (s->phase != PH_RUN || !usable || s->settling) {
        return;
    }
    // The mean lags by half its window; in a fast turn that is an error, so wait for a slower one
    if (norm3(s->w_lp) > 25.0f * DEG) {
        return;
    }
    mag_offset_step(s, a);
    if (s->odd_t > 0.0f) { // wait and see; meanwhile the gyro has the heading
        return;
    }
    if (++s->mag_n >= 5 || !s->yoff_on) { // every fifth: errors are slow, work is not free
        s->mag_n = 0;
        mag_heading_step(s, a, 0.5f);
    }
}

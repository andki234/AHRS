// SPDX-License-Identifier: GPL-3.0-or-later
// A deliberately simple attitude engine: a nonlinear complementary observer with an explicit
// error budget. No Kalman filter, so that it can serve as an independent check of one.
//
// Frames: "body" (X forward, Y right, Z down) and a level "gyro frame" E whose Z axis is down and
// whose horizontal direction is arbitrary. The quaternion q (body to E) is only ever corrected about
// horizontal axes. The angle from E to north is a separate number, so neither the compass nor a wrong
// heading can tilt the horizon through q.
//
// Every sample:  integrate the gyro, rotate the specific force into E and add it up.
// Every 50 ms:   compare the mean specific force with gravity plus the acceleration the aircraft is
//                believed to have, and level slowly on the difference.
//   Without GPS that acceleration is centripetal: remembered airspeed x turn rate. The airspeed is
//   carried by integrating forward acceleration, and in a turn it is refined by the load factor,
//   which gives the bank of a level turn without knowing which way is down.
//   With GPS it is the change of GPS velocity over the same time interval.
// The tilt variance (2x2, forward/right) follows simple rules: it grows with the gyro bias
// uncertainty, and levelling can only bring it down to the uncertainty of the reference used.
//
// Published ideas used (no code taken):
//   R. Mahony, T. Hamel, J.-M. Pflimlin, "Nonlinear complementary filters on the special orthogonal
//     group", IEEE Trans. Automatic Control 53(5), 2008: the observer with bias integrator.
//   D. Laidig, T. Seel, "VQF: Highly accurate IMU orientation estimation with bias estimation and
//     magnetic disturbance rejection", Information Fusion 91, 2023: averaging the specific force in
//     the near-inertial frame, and heading as a separate angle.
//   M.-D. Hua, "Attitude estimation for accelerated vehicles using GPS/INS measurements", Control
//     Engineering Practice 18(7), 2010: GPS velocity as the acceleration reference.
//   G. Troni, L. Whitcomb, "Adaptive estimation of measurement bias in three-dimensional field
//     sensors with angular rate sensors", RSS 2013: compass offset from rotation measured by gyros.
#include <math.h>
#include <string.h>

#include "engine_robust.h"

#define PI_F 3.14159265f
#define DEG (PI_F / 180.0f)
#define G0 9.80665f

#define BLOCK_S 0.05f
#define HIST 20             // blocks of history, 1 s: covers the GPS latency
#define DT_MAX 0.02f        // longer steps count as a gap in the data
#define GAP_LOST_S 1.5f     // after this much missing data the attitude is unknown
#define GYRO_SAT (495.0f * DEG)
#define ACC_SAT 15.8f
#define STUCK_ALL_S 0.06f   // all axes frozen: sensor noise makes this impossible within a few samples
#define STUCK_ONE_S 0.5f
#define BAD_FAIL_S 0.1f     // unusable data for this long: do not show the attitude
#define GOOD_CLEAR_S 0.5f
#define SILENT_MAX 8         // compass readings (80 Hz) without any IMU sample: the IMU has stopped

#define BIAS_MAX (8.0f * DEG)
#define BIAS_REST_SIG (0.004f * DEG) // left after averaging at rest
#define BIAS_TEMP (0.012f * DEG)     // per degC
#define BIAS_WALK (0.0004f * DEG)    // per s, ageing not explained by temperature
#define BIAS_SIG_MIN (0.006f * DEG)
#define ACC_OFFSET_SIG 0.022f        // g: 20 mg offset and 0.5 deg alignment; the horizon inherits it
#define ACC_OFFSET_MAX 0.05f

#define TILT_LOST (40.0f * DEG)
#define SHOW_FAIL (8.0f * DEG)  // 1-sigma above which the attitude is not shown
#define SHOW_AGAIN (5.0f * DEG)
#define SPEED_MAX 110.0f        // m/s; an acceleration that would lead beyond this is a tilt error
#define SIDE_MAX 6.0f
#define FORE_MAX 32.0f          // m/s gained or lost in half a minute: more than take-off or braking give
#define GNSS_FRESH_S 1.0f
#define POS_DOUBT_S 30.0f // a position that contradicts the GPS velocity is not used for this long
#define TRACK_SIG (12.0f * DEG) // heading minus track: wind and sideslip
#define HEADING_OK (10.0f * DEG)
#define DECLINATION_SIG (3.0f * DEG) // the compass shows magnetic north

typedef struct {
    float i[3]; // integral of kinematic acceleration in E, m/s
    float t;
} hist_t;

typedef struct {
    ahrs_mode_t mode;
    bool running;    // the observer runs; false until the first alignment
    bool settled;    // the first attitude may be shown
    float run_time;
    bool acc_cal;

    float q[4];
    float bias[3];
    float acc_off[3]; // accelerometer offset found in turns with GPS, g
    float pf, pr, pfr; // tilt variance along forward and right, rad^2
    float sig_b;       // gyro bias, levelling axes, rad/s
    float sig_bz;      // gyro bias, yaw axis
    float sig_acc;
    float temp, temp_ref;
    bool temp_ok;

    // input checks
    float last_gyro[3], last_acc[3], same_g[3], same_a[3];
    float bad_time, good_time, lost_time;
    float use_gyro[3], use_acc[3]; // last believed sample
    int silent; // compass readings since the last IMU sample

    // block accumulator
    float bt, sum_f[3], sum_g[3], sum_a[3];
    float turn;    // earth-vertical rate, rad/s
    float acc_lp[3];
    float res_f, res_r; // smoothed residual, g
    float side;    // m/s a sideways residual would have built up lately
    float fore;    // the same forward

    // airspeed
    float v, pv;
    float load0;   // |f| at rest, g
    float turn_lp, turn_time;

    // rest detection, one-second windows
    float wt, w_g[3], w_a[3], w_min[3], w_max[3];
    float prev_g[3], prev_a[3], w_m[3];
    int w_mn;
    int still;     // consecutive quiet windows
    float still_g[3], still_a[3], still_m[3];

    // GPS
    hist_t h[HIST];
    int hn, hi;
    float t, vint[3];
    ahrs_gnss_t fix;
    float fix_age; // since delivery of the last valid fix
    double ref_lat, ref_lon; // last believed position, carried forward with the GPS velocity
    float ref_wait;          // s since a fix agreed with it
    bool ref_ok, pos_ok;
    bool base_ok;
    float base_v[3], base_i[3], base_t, base_turn, turn_int;
    int rejects;
    float rate_max; // fastest rotation since the last fix, rad/s
    float gps_time, track_lp;

    // heading
    float yaw_off, sig_yaw;
    float sc, ss, se; // correlation of GPS and inertial velocity changes

    // compass
    float mag[3], mag_age;
    bool mag_seen;
    float ms_n, ms_r[3][3], ms_m[3], ms_rm[3], ms_mm;
    float ms_fwd[3], ms_wait;
    float m_off[3], m_e[3], m_sig;
    bool m_ok;
    float m_bad;
} rob_t;

static float clampf(float x, float lo, float hi)
{
    return x < lo ? lo : (x > hi ? hi : x);
}

static float sq(float x)
{
    return x * x;
}

static float wrap(float a)
{
    if (!(fabsf(a) < 1e3f)) { // no real angle, and subtracting would never end
        return NAN;
    }
    while (a > PI_F) {
        a -= 2.0f * PI_F;
    }
    while (a < -PI_F) {
        a += 2.0f * PI_F;
    }
    return a;
}

static bool finite3(const float v[3])
{
    return isfinite(v[0]) && isfinite(v[1]) && isfinite(v[2]);
}

static float norm3(const float v[3])
{
    return sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

// Rotation matrix, body to E
static void q_matrix(const float q[4], float r[3][3])
{
    const float w = q[0], x = q[1], y = q[2], z = q[3];
    r[0][0] = 1.0f - 2.0f * (y * y + z * z);
    r[0][1] = 2.0f * (x * y - w * z);
    r[0][2] = 2.0f * (x * z + w * y);
    r[1][0] = 2.0f * (x * y + w * z);
    r[1][1] = 1.0f - 2.0f * (x * x + z * z);
    r[1][2] = 2.0f * (y * z - w * x);
    r[2][0] = 2.0f * (x * z - w * y);
    r[2][1] = 2.0f * (y * z + w * x);
    r[2][2] = 1.0f - 2.0f * (x * x + y * y);
}

static void to_earth(const float r[3][3], const float b[3], float e[3])
{
    for (int i = 0; i < 3; i++) {
        e[i] = r[i][0] * b[0] + r[i][1] * b[1] + r[i][2] * b[2];
    }
}

static void to_body(const float r[3][3], const float e[3], float b[3])
{
    for (int i = 0; i < 3; i++) {
        b[i] = r[0][i] * e[0] + r[1][i] * e[1] + r[2][i] * e[2];
    }
}

static void q_normalize(float q[4])
{
    const float inv = 1.0f / sqrtf(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    for (int i = 0; i < 4; i++) {
        q[i] *= inv;
    }
}

// Horizontal unit vector of the nose in E. In a vertical attitude it is undefined; X is as good as any.
static void forward_dir(const float r[3][3], float f[2])
{
    const float n = sqrtf(r[0][0] * r[0][0] + r[1][0] * r[1][0]);
    f[0] = n > 0.05f ? r[0][0] / n : 1.0f;
    f[1] = n > 0.05f ? r[1][0] / n : 0.0f;
}

static float tilt_var(const rob_t *s)
{
    // Larger eigenvalue: the worst direction, which may lie between roll and pitch
    const float m = 0.5f * (s->pf + s->pr), d = 0.5f * (s->pf - s->pr);
    return m + sqrtf(d * d + s->pfr * s->pfr);
}

static float tilt_sigma(const rob_t *s)
{
    return sqrtf(tilt_var(s) + s->sig_acc * s->sig_acc);
}

static void set_tilt_var(rob_t *s, float p)
{
    s->pf = s->pr = p;
    s->pfr = 0.0f;
}

static void add_tilt_var(rob_t *s, float p)
{
    const float lim = TILT_LOST * TILT_LOST;
    s->pf = fminf(s->pf + p, lim);
    s->pr = fminf(s->pr + p, lim);
}

static void window_restart(rob_t *s)
{
    s->wt = 0.0f;
    s->w_mn = 0;
    for (int i = 0; i < 3; i++) {
        s->w_g[i] = s->w_a[i] = s->w_m[i] = 0.0f;
        s->w_min[i] = 1e9f;
        s->w_max[i] = -1e9f;
    }
}

static void mag_forget(rob_t *s)
{
    s->ms_n = s->ms_mm = 0.0f;
    memset(s->ms_r, 0, sizeof(s->ms_r));
    memset(s->ms_m, 0, sizeof(s->ms_m));
    memset(s->ms_rm, 0, sizeof(s->ms_rm));
    memset(s->ms_fwd, 0, sizeof(s->ms_fwd));
    s->m_ok = false;
    s->m_bad = 0.0f;
}

static void robust_init(void *p)
{
    rob_t *s = p;
    memset(s, 0, sizeof(*s));
    s->q[0] = 1.0f;
    s->mode = AHRS_ALIGN;
    s->sig_yaw = PI_F;
    s->load0 = 1.0f;
    s->fix_age = 1e3f;
    s->mag_age = 1e3f;
    s->sig_acc = ACC_OFFSET_SIG;
    s->pv = sq(40.0f);
    window_restart(s);
}

static void level_from(rob_t *s, const float a[3])
{
    const float r = 0.5f * atan2f(-a[1], -a[2]);
    const float p = 0.5f * atan2f(a[0], sqrtf(a[1] * a[1] + a[2] * a[2]));
    const float cr = cosf(r), sr = sinf(r), cp = cosf(p), sp = sinf(p);
    s->q[0] = cr * cp;
    s->q[1] = sr * cp;
    s->q[2] = cr * sp;
    s->q[3] = -sr * sp;
}

static void start_running(rob_t *s)
{
    s->running = true;
    s->run_time = 0.0f;
    s->res_f = s->res_r = s->side = s->fore = 0.0f;
    s->base_ok = false;
    s->hn = 0;
    s->lost_time = 0.0f;
}

static bool gps_fresh(const rob_t *s)
{
    return s->fix_age < GNSS_FRESH_S;
}

static float gps_speed(const rob_t *s)
{
    return sqrtf(sq(s->fix.vel_ned[0]) + sq(s->fix.vel_ned[1]));
}

// Rotate q by the small angle (x, y, 0) about axes of E
static void tilt_by(rob_t *s, float x, float y)
{
    float *q = s->q;
    const float a = 0.5f * x, b = 0.5f * y;
    const float w0 = q[0], x0 = q[1], y0 = q[2], z0 = q[3];
    q[0] = w0 - a * x0 - b * y0;
    q[1] = x0 + a * w0 + b * z0;
    q[2] = y0 + b * w0 - a * z0;
    q[3] = z0 + a * y0 - b * x0;
    q_normalize(q);
}

// Level on a residual (measured minus expected horizontal specific force, in E, g) and let the
// gyro bias take over what has to be corrected again and again.
static void level_step(rob_t *s, const float r[3][3], const float res[2], float k, float ki)
{
    const float c[3] = {-res[1], res[0], 0.0f};
    tilt_by(s, k * c[0], k * c[1]);
    if (ki > 0.0f) {
        float cb[3] = {0};
        to_body(r, c, cb);
        for (int i = 0; i < 3; i++) {
            s->bias[i] = clampf(s->bias[i] - ki * cb[i], -BIAS_MAX, BIAS_MAX);
        }
    }
}

// How much of a tilt correction is blamed on the gyro bias, 1/s. Critical damping while the bias is
// unknown, but a well-known bias must not pay for an attitude that was lost for another reason.
static float bias_share(const rob_t *s, float k, float sig)
{
    return fminf(0.25f * k, s->sig_b / sig);
}

static void bias_sigma_towards(rob_t *s, float floor_sig, float frac)
{
    if (s->sig_b > floor_sig) {
        s->sig_b += (floor_sig - s->sig_b) * fminf(frac, 1.0f);
    }
}

// ---- Rest: one-second windows ---------------------------------------------------------------

// True when the window that just ended looks like standing still. The caller adds what else it knows.
static bool window_quiet(rob_t *s, float g[3], float a[3])
{
    bool quiet = true;
    const float n = s->wt;
    for (int i = 0; i < 3; i++) {
        g[i] = s->w_g[i] / n;
        a[i] = s->w_a[i] / n;
        quiet = quiet && s->w_max[i] - s->w_min[i] < 1.0f * DEG && fabsf(g[i]) < BIAS_MAX;
        quiet = quiet && fabsf(g[i] - s->prev_g[i]) < 0.06f * DEG && fabsf(a[i] - s->prev_a[i]) < 0.006f;
    }
    const float mag = norm3(a);
    quiet = quiet && mag > 0.93f && mag < 1.07f;
    // A steady turn looks like gyro bias, but it turns the magnetic field: with the weakest usual
    // horizontal field of 0.17 gauss, 2 mG in 2 s is 0.3 deg/s, or less than 2 degrees of bank.
    if (s->w_mn > 10) {
        const float follow = s->still < 3 ? 0.0f : 0.3f;
        for (int i = 0; i < 3; i++) {
            const float mi = s->w_m[i] / (float)s->w_mn;
            quiet = quiet && (s->still == 0 || fabsf(mi - s->still_m[i]) < 0.002f);
            s->still_m[i] = s->still == 0 || !quiet ? mi : s->still_m[i] + follow * (mi - s->still_m[i]);
        }
    } else {
        // No compass: only a slow turn could now pass for bias
        quiet = quiet && norm3(g) < 1.5f * DEG;
    }
    if (gps_fresh(s) && gps_speed(s) > 1.0f) {
        quiet = false;
    }
    memcpy(s->prev_g, g, sizeof(s->prev_g));
    memcpy(s->prev_a, a, sizeof(s->prev_a));
    return quiet;
}

static void update_mode(rob_t *s);

static void rest_window(rob_t *s)
{
    float g[3] = {0}, a[3] = {0};
    bool quiet = window_quiet(s, g, a), slow = true;
    if (s->running && s->settled && s->mode != AHRS_FAIL) {
        // Smooth flight can look like this. Rest needs a speed that may be zero and an unchanged bias.
        const float lim = 0.15f * DEG + 4.0f * s->sig_b;
        slow = s->v - 2.0f * sqrtf(s->pv) < 3.0f;
        for (int i = 0; i < 3; i++) {
            quiet = quiet && fabsf(g[i] - s->bias[i]) < lim;
        }
    }
    // Aligned without GPS in what was an acceleration: more than 1 g then, and less when it ends
    if (s->running && s->settled && s->mode != AHRS_FAIL && s->run_time < 25.0f && !gps_fresh(s) &&
        s->acc_cal && s->load0 > 1.005f && norm3(a) < s->load0 - 0.006f) {
        s->running = s->settled = false;
        s->still = 0;
        update_mode(s);
        return;
    }
    // Steady braking or a take-off run is just as quiet, but it adds to gravity
    if (s->settled && fabsf(norm3(a) - s->load0) > 0.005f) {
        quiet = false;
    }
    if (!quiet) {
        s->still = 0;
        return;
    }
    if (s->still == 0) {
        memset(s->still_g, 0, sizeof(s->still_g));
        memset(s->still_a, 0, sizeof(s->still_a));
    }
    s->still++;
    const float w = 1.0f / (float)(s->still < 60 ? s->still : 60);
    for (int i = 0; i < 3; i++) {
        s->still_g[i] += w * (g[i] - s->still_g[i]);
        s->still_a[i] += w * (a[i] - s->still_a[i]);
    }
    // Once the attitude was lost, what passes the check above for 15 s cannot be an acceleration:
    // it would have changed the speed by more than a landing does.
    const bool first = !s->running || !s->settled || s->mode == AHRS_FAIL;
    if (s->still < (s->settled && first ? 15 : 3)) {
        return;
    }
    if (first) {
        level_from(s, s->still_a);
        start_running(s);
        s->settled = true;
        s->sig_yaw = PI_F;
        s->sc = s->ss = s->se = 0.0f;
        mag_forget(s);
        set_tilt_var(s, sq(0.3f * DEG));
        s->sig_b = s->sig_bz = 0.02f * DEG;
    }
    if (!slow) {
        // Smooth flight, or standing still with a wrong idea of the speed. If the attitude claims an
        // acceleration that this long quiet spell at exactly 1 g rules out, both are wrong.
        const float claim = sqrtf(sq(s->res_f) + sq(s->res_r));
        if (s->still >= 15 && claim > 0.08f && !gps_fresh(s)) {
            s->pf = fmaxf(s->pf, sq(claim));
            s->pr = fmaxf(s->pr, sq(claim));
            s->v = 40.0f;
            s->pv = sq(40.0f);
        }
        return;
    }
    memcpy(s->bias, s->still_g, sizeof(s->bias));
    const float sb = sqrtf(sq(BIAS_REST_SIG) + sq(0.0045f * DEG) / (float)s->still);
    s->sig_b = fminf(s->sig_b, sb);
    s->sig_bz = fminf(s->sig_bz, sb);
    s->load0 = norm3(s->still_a);
    s->v = 0.0f;
    s->pv = 1.0f;
}

// ---- Compass --------------------------------------------------------------------------------

// Solve a symmetric 3x3 system and return the inverse; false if it is singular
static bool inv3(const float a[3][3], float o[3][3])
{
    const float c00 = a[1][1] * a[2][2] - a[1][2] * a[2][1];
    const float c01 = a[1][2] * a[2][0] - a[1][0] * a[2][2];
    const float c02 = a[1][0] * a[2][1] - a[1][1] * a[2][0];
    const float det = a[0][0] * c00 + a[0][1] * c01 + a[0][2] * c02;
    if (!(fabsf(det) > 1e-12f)) {
        return false;
    }
    const float d = 1.0f / det;
    o[0][0] = c00 * d;
    o[0][1] = o[1][0] = c01 * d;
    o[0][2] = o[2][0] = c02 * d;
    o[1][1] = (a[0][0] * a[2][2] - a[0][2] * a[2][0]) * d;
    o[1][2] = o[2][1] = (a[0][1] * a[2][0] - a[0][0] * a[2][1]) * d;
    o[2][2] = (a[0][0] * a[1][1] - a[0][1] * a[1][0]) * d;
    return true;
}

// The compass reads  m = R'(field in E) + offset.  Both unknowns follow from a least-squares fit once
// the aircraft has turned; until then the compass is not used, because an offset of 0.4 gauss is
// larger than the horizontal field and nothing in a single reading reveals it.
static void mag_block(rob_t *s, const float r[3][3], float dt)
{
    s->ms_wait += dt;
    if (!s->mag_seen || s->mag_age > 0.1f || s->ms_wait < 0.2f) {
        return;
    }
    const float wait = s->ms_wait;
    s->ms_wait = 0.0f;
    const float *m = s->mag;

    if (s->m_ok) {
        float pred[3] = {0}, lev[3] = {0}, cal[3] = {0};
        to_body(r, s->m_e, pred);
        float err = 0.0f;
        for (int i = 0; i < 3; i++) {
            cal[i] = m[i] - s->m_off[i];
            err += sq(cal[i] - pred[i]);
        }
        if (err > sq(0.05f)) {
            // A disturbance, or a field that has really changed: ignore it, start over if it stays
            s->m_bad += wait;
            if (s->m_bad > 120.0f) {
                mag_forget(s);
            }
            return;
        }
        s->m_bad = fmaxf(0.0f, s->m_bad - wait);
        to_earth(r, cal, lev);
        const float hor = sqrtf(lev[0] * lev[0] + lev[1] * lev[1]);
        if (hor > 0.08f) {
            const float sig = sqrtf(sq(s->m_sig / hor) + sq(DECLINATION_SIG));
            const float meas = -atan2f(lev[1], lev[0]);
            if (s->sig_yaw > 1.0f) {
                s->yaw_off = meas;
                s->sig_yaw = sig;
            } else if (s->sig_yaw > sig) {
                const float k = 0.02f * s->sig_yaw / (s->sig_yaw + sig);
                s->yaw_off = wrap(s->yaw_off + k * wrap(meas - s->yaw_off));
                s->sig_yaw += k * (sig - s->sig_yaw);
            }
        }
    }

    // Take a reading for the fit whenever the attitude has changed by a few degrees
    const float moved = sq(r[0][0] - s->ms_fwd[0]) + sq(r[1][0] - s->ms_fwd[1]) + sq(r[2][1] - s->ms_fwd[2]);
    if (moved < sq(4.0f * DEG)) {
        return;
    }
    s->ms_fwd[0] = r[0][0];
    s->ms_fwd[1] = r[1][0];
    s->ms_fwd[2] = r[2][1];
    const float keep = 0.995f;
    float re[3] = {0};
    to_earth(r, m, re);
    s->ms_n = keep * s->ms_n + 1.0f;
    s->ms_mm *= keep;
    for (int i = 0; i < 3; i++) {
        s->ms_m[i] = keep * s->ms_m[i] + m[i];
        s->ms_rm[i] = keep * s->ms_rm[i] + re[i];
        s->ms_mm += m[i] * m[i];
        for (int j = 0; j < 3; j++) {
            s->ms_r[i][j] = keep * s->ms_r[i][j] + r[i][j];
        }
    }
    if (s->ms_n < 12.0f) {
        return;
    }
    const float n = s->ms_n;
    const float noise = 0.012f; // gauss: soft iron and small disturbances, not sensor noise
    float a[3][3] = {0}, inv[3][3] = {0}, b[3] = {0}, off[3] = {0}, me[3] = {0};
    for (int i = 0; i < 3; i++) {
        b[i] = s->ms_m[i];
        for (int k = 0; k < 3; k++) {
            b[i] -= s->ms_r[k][i] * s->ms_rm[k] / n;
        }
        for (int j = 0; j < 3; j++) {
            a[i][j] = i == j ? n + sq(noise / 0.5f) : 0.0f;
            for (int k = 0; k < 3; k++) {
                a[i][j] -= s->ms_r[k][i] * s->ms_r[k][j] / n;
            }
        }
    }
    if (!inv3((const float(*)[3])a, inv)) {
        return;
    }
    for (int i = 0; i < 3; i++) {
        off[i] = inv[i][0] * b[0] + inv[i][1] * b[1] + inv[i][2] * b[2];
    }
    float sse = s->ms_mm;
    for (int i = 0; i < 3; i++) {
        me[i] = s->ms_rm[i];
        for (int j = 0; j < 3; j++) {
            me[i] -= s->ms_r[i][j] * off[j];
        }
        me[i] /= n;
        sse -= me[i] * s->ms_rm[i] + off[i] * s->ms_m[i];
    }
    const float rms2 = fmaxf(sse, 0.0f) / n;
    // Correlated errors do not average out, hence the factor
    const float var = (rms2 + sq(noise)) * 8.0f * fmaxf(inv[0][0], inv[1][1]);
    const float hor2 = me[0] * me[0] + me[1] * me[1];
    const float tot2 = hor2 + me[2] * me[2];
    s->m_ok = rms2 < sq(0.03f) && hor2 > sq(0.1f) && tot2 > sq(0.2f) && tot2 < sq(0.75f) && var < sq(0.05f);
    if (s->m_ok) {
        memcpy(s->m_off, off, sizeof(off));
        memcpy(s->m_e, me, sizeof(me));
        s->m_sig = sqrtf(var + sq(noise));
    }
}

// Weight of a residual (g) for a given variance of the prediction
static float accept(float res, float p)
{
    return 1.0f / (1.0f + sq(res * res / (4.0f * (p + sq(0.010f)))));
}

// ---- Levelling without GPS ------------------------------------------------------------------

static void level_free(rob_t *s, const float r[3][3], const float f[3], float dt)
{
    float u[2] = {0};
    forward_dir(r, u);
    const float w = s->turn;
    // Expected horizontal specific force: centripetal, to the right in a right turn
    const float ac = s->v * w / G0;
    const float rf = f[0] * u[0] + f[1] * u[1];
    const float rr = -f[0] * u[1] + f[1] * u[0] - ac;
    const float lp = dt / 2.0f;
    s->res_f += lp * (rf - s->res_f);
    s->res_r += lp * (rr - s->res_r);

    s->turn_lp += lp * (w - s->turn_lp);
    const float wl = s->turn_lp;
    const bool turning = fabsf(wl) > 1.0f * DEG;
    s->turn_time = turning && wl * w > 0.0f ? s->turn_time + dt : 0.0f;

    // Turn uncertainty of the lateral reference
    const float sv = sqrtf(s->pv);
    const float st2 = sq(w * sv / G0) + sq(s->v * s->sig_bz / G0);

    // ---- airspeed
    s->v += G0 * rf * dt;
    s->pv += (sq(0.8f) + 2.0f * sv * G0 * 0.05f * sqrtf(s->pf)) * dt;
    float unexplained = 0.0f;
    if (s->v > SPEED_MAX || s->v < -5.0f) {
        s->v = clampf(s->v, -5.0f, SPEED_MAX);
        unexplained = fabsf(s->res_f);
    }
    s->pv = fminf(s->pv, sq(40.0f));
    // Short yawing (gusts, the start of a slip) says nothing about speed: wait for an established turn
    if (s->turn_time > 5.0f && fabsf(wl) > 1.5f * DEG) {
        // From the bank held by the gyro: exact mirror image of levelling on the airspeed below, so
        // that the two can never talk each other into being certain.
        const float to_v = G0 / wl;
        const float pvr = s->pr * sq(to_v);
        const float kv = 0.2f * dt * s->pv / (s->pv + pvr);
        s->v += kv * to_v * s->res_r;
        s->pv += 2.0f * kv * (fminf(pvr, s->pv) - s->pv);
        // From the load factor: sqrt(1 + (v w / g)^2) in a turn without lasting vertical acceleration
        const float ld = norm3(s->acc_lp) - (s->load0 - 1.0f);
        const float al = s->v * wl / G0;
        const float pred = sqrtf(1.0f + al * al);
        const float hv = s->v * wl * wl / (G0 * G0 * pred);
        if (s->v > 5.0f && fabsf(hv) > 1e-5f) {
            const float floor2 = sq(0.006f / hv); // offset change, slow climbs and descents
            if (s->pv > floor2) {
                const float r_n = sq(0.04f) * 3.0f / dt; // vertical motion, correlated over seconds
                const float kn = s->pv * hv / (s->pv * hv * hv + r_n);
                s->v += kn * clampf(ld - pred, -0.1f, 0.1f);
                s->pv += kn * hv * (floor2 - s->pv);
            }
        }
        s->v = clampf(s->v, 0.0f, SPEED_MAX);
    }

    // ---- sideways: nothing but a tilt error lasts outside a turn
    s->side += (G0 * rr - s->side / 15.0f) * dt;
    const float lean = s->side / (15.0f * G0); // the tilt error that would explain it, rad
    if (sq(lean) > 4.0f * (s->pr + st2) && fabsf(s->side) > SIDE_MAX) {
        s->pr = sq(lean);
    }
    // Forward, real speed changes are large, but no aircraft here accelerates for half a minute
    s->fore += (G0 * rf - s->fore / 30.0f) * dt;
    if (fabsf(s->fore) > FORE_MAX) {
        s->pf = fmaxf(s->pf, sq(s->fore / (30.0f * G0)));
    }
    if (unexplained > 0.0f) {
        s->pf = fmaxf(s->pf, sq(unexplained));
        s->pr = fmaxf(s->pr, sq(unexplained));
    }

    // ---- gains
    const float sig = sqrtf(tilt_var(s));
    const float dv = 5.0f / G0;  // speed change that is taken for tilt, m/s over g
    // The best gain balances bias drift against that; a lost attitude is recovered faster
    const float lost = clampf((sig - 5.0f * DEG) / (5.0f * DEG), 0.0f, 1.0f);
    const float k0 = clampf(sqrtf(s->sig_b / dv), 0.010f, 0.05f) + 0.08f * lost;
    // A residual far beyond the budget is an acceleration
    const float gf = accept(s->res_f, s->pf);
    const float gr = accept(s->res_r, s->pr + st2);
    // Load factors far from the expected one mean manoeuvring
    const float n = -f[2];
    const float gn = 1.0f / (1.0f + sq(sq((n - 1.0f) / 0.25f)));
    const float kf = k0 * gf * gn;
    const float kr = k0 * gr * gn * s->pr / (s->pr + st2);
    const float straight = turning ? 0.0f : 1.0f;
    // Separate gains along the two axes, then back to E
    const float cf = kf * rf, cr = kr * rr;
    const float res[2] = {cf * u[0] - cr * u[1], cf * u[1] + cr * u[0]};
    const float ki = bias_share(s, k0, sig) * straight;
    level_step(s, r, res, dt, ki * dt);

    // ---- error budget
    const float mf = sq(0.004f) + sq(k0 * dv);
    const float mr = mf + st2;
    if (s->pf > mf) {
        s->pf += 2.0f * kf * dt * (mf - s->pf);
    }
    if (s->pr > mr) {
        s->pr += 2.0f * kr * dt * (mr - s->pr);
    }
    s->pfr *= 1.0f - (kf + kr) * dt;
    bias_sigma_towards(s, 0.02f * DEG, 0.25f * fminf(kf, kr) * straight * dt);
}

// ---- GPS ------------------------------------------------------------------------------------

static bool history_at(const rob_t *s, float t, float out[3])
{
    // Newest first; the partly filled block counts as the newest point
    float t1 = s->t + s->bt;
    float i1[3] = {0};
    for (int i = 0; i < 3; i++) {
        i1[i] = s->vint[i] + s->sum_f[i] * G0;
    }
    i1[2] += G0 * s->bt;
    for (int k = 0; k < s->hn; k++) {
        const hist_t *h = &s->h[(s->hi + HIST - 1 - k) % HIST];
        if (t >= h->t) {
            const float d = t1 - h->t;
            const float x = d > 1e-4f ? clampf((t - h->t) / d, 0.0f, 1.0f) : 0.0f;
            for (int i = 0; i < 3; i++) {
                out[i] = h->i[i] + x * (i1[i] - h->i[i]);
            }
            return true;
        }
        t1 = h->t;
        memcpy(i1, h->i, sizeof(i1));
    }
    return false;
}

static void set_base(rob_t *s, const float v[3], const float i[3], float t)
{
    memcpy(s->base_v, v, sizeof(s->base_v));
    memcpy(s->base_i, i, sizeof(s->base_i));
    s->base_t = t;
    s->turn_int = 0.0f;
    s->base_ok = true;
    s->rejects = 0;
}

static void level_gnss(rob_t *s, const ahrs_gnss_t *m)
{
    const float t = s->t + s->bt - clampf(m->age_s, 0.0f, 0.8f);
    float in[3] = {0};
    if (!history_at(s, t, in)) {
        return;
    }
    const float dt = t - s->base_t;
    if (!s->base_ok || dt > 1.5f || dt < 0.0f) {
        set_base(s, m->vel_ned, in, t);
        return;
    }
    if (dt < 0.05f) {
        return;
    }
    const float gx = m->vel_ned[0] - s->base_v[0], gy = m->vel_ned[1] - s->base_v[1];
    const float ix = in[0] - s->base_i[0], iy = in[1] - s->base_i[1];
    // The antenna is not at the IMU: rotation moves it by an unknown amount
    const float sv = clampf(m->vel_sigma_mps, 0.05f, 5.0f) + 0.5f * s->rate_max;
    s->rate_max = 0.0f;
    // An impossible jump is a receiver fault. Give up on the old reference if it persists.
    const float jump = sqrtf(gx * gx + gy * gy);
    if (jump > 2.0f * G0 * dt + 1.0f + 4.0f * sv) {
        if (++s->rejects > 5) {
            s->base_ok = false;
        }
        return;
    }
    const float w = s->turn_int / dt;
    const float spd = sqrtf(sq(m->vel_ned[0]) + sq(m->vel_ned[1]));
    float r[3][3] = {0}, u[2] = {0};
    q_matrix(s->q, r);
    forward_dir(r, u);

    // ---- heading: the same velocity change seen in both frames
    const float gg = gx * gx + gy * gy;
    const float acc = sqrtf(gg) / (G0 * dt);
    const float pt = tilt_var(s) + sq(s->sig_acc);
    const float keep = 1.0f - dt / 30.0f;
    s->sc = s->sc * keep + ix * gx + iy * gy;
    s->ss = s->ss * keep + ix * gy - iy * gx;
    s->se = s->se * keep + gg;
    if (s->sig_yaw > 0.6f) {
        // Unknown heading: wait for a clear velocity change, about 8 m/s in all
        const float c = sqrtf(s->sc * s->sc + s->ss * s->ss);
        if (acc > 0.08f && gg > sq(3.0f * sv) && s->se > 6.0f && c > 0.8f * s->se && pt < sq(5.0f * DEG)) {
            s->yaw_off = atan2f(s->ss, s->sc);
            s->sig_yaw = 0.25f;
        }
    } else if (acc > 0.03f) {
        const float cy = cosf(s->yaw_off), sy = sinf(s->yaw_off);
        const float px = cy * ix - sy * iy, py = sy * ix + cy * iy;
        const float err = clampf((px * gy - py * gx) / gg, -0.5f, 0.5f);
        // Tilt and accelerometer offset turn the measured acceleration; that does not average out
        const float fl = pt / sq(acc);
        const float py2 = sq(s->sig_yaw);
        const float k = 0.15f * py2 / (py2 + fl + 2.0f * sq(sv) / gg);
        s->yaw_off = wrap(s->yaw_off + k * err);
        if (py2 > fl) {
            s->sig_yaw = sqrtf(py2 + 2.0f * k * (fl - py2));
        }
    }

    const bool flying = spd > 20.0f && sq(s->base_v[0]) + sq(s->base_v[1]) > 400.0f;
    float track = 0.0f; // turn rate of the GPS track
    if (flying) {
        track = (s->base_v[0] * m->vel_ned[1] - s->base_v[1] * m->vel_ned[0]) / (spd * spd * dt);
        s->track_lp += dt / 3.0f * (track - s->track_lp);
    }
    // Started in motion: nothing is known about the yaw bias, and in a turn a wrong heading, a wrong
    // pitch and a wrong bias explain each other. The track is within some ten degrees of the heading.
    if (!s->settled && flying) {
        const float yaw = atan2f(r[1][0], r[0][0]) + s->yaw_off;
        const float err = wrap(atan2f(m->vel_ned[1], m->vel_ned[0]) - yaw);
        const float ky = 0.2f;
        s->yaw_off = wrap(s->yaw_off + ky * dt * err);
        for (int i = 0; i < 3; i++) {
            s->bias[i] = clampf(s->bias[i] - 0.25f * ky * ky * dt * err * r[2][i], -BIAS_MAX, BIAS_MAX);
        }
        s->sig_yaw += ky * dt * (TRACK_SIG - s->sig_yaw);
        // In wind the track turns up to a quarter faster or slower than the nose
        const float fl = 0.05f * DEG + 0.25f * fabsf(s->track_lp);
        s->sig_bz += 0.25f * ky * dt * (fl - s->sig_bz);
    } else if (flying) {
        // Straight by GPS: the track does not turn, so what the gyro still sees is bias. A slip changes
        // the heading without the track, hence a gain that falls with the uncertainty.
        if (fabsf(s->track_lp) < 0.7f * DEG) {
            const float g = fminf(0.05f, s->sig_bz / (8.0f * DEG)) * dt;
            for (int i = 0; i < 3; i++) {
                s->bias[i] = clampf(s->bias[i] + g * (w - track) * r[2][i], -BIAS_MAX, BIAS_MAX);
            }
            s->sig_bz += g * (0.02f * DEG - s->sig_bz);
        }
    }

    if (s->settled && s->sig_yaw > 0.6f && spd > 25.0f && fabsf(w) < 1.5f * DEG) {
        // No other heading by now: the track is good enough to level with, though not to show
        s->yaw_off = wrap(atan2f(m->vel_ned[1], m->vel_ned[0]) - atan2f(r[1][0], r[0][0]));
        s->sig_yaw = TRACK_SIG;
    }

    // ---- levelling, forward and right separately: a heading error turns the acceleration of a turn
    // into a forward error, and that of a take-off into a sideways one
    const float cy = cosf(s->yaw_off), sy = sinf(s->yaw_off);
    const float ex = cy * gx + sy * gy, ey = -sy * gx + cy * gy; // GPS velocity change in E
    const float gdt = 1.0f / (G0 * dt);
    const float af = (ex * u[0] + ey * u[1]) * gdt, ar = (-ex * u[1] + ey * u[0]) * gdt;
    const float ff = (ix * u[0] + iy * u[1]) * gdt, fr = (-ix * u[1] + iy * u[0]) * gdt;
    const float spsi = fminf(s->sig_yaw, 1.4f);
    const float sr2 = sq(af * spsi) + sq(0.5f * ar * spsi * spsi);
    float sf2 = sq(ar * spsi) + sq(0.5f * af * spsi * spsi);
    float rf = ff - af;
    if (s->settled && fabsf(w) > 1.5f * DEG && spd > 20.0f) {
        // In a turn, constant airspeed can be the better reference, and it needs no heading
        const float sc2 = sq(0.02f) + sq(fminf(fabsf(ff), 0.3f) * 0.5f);
        rf += sf2 / (sf2 + sc2) * af;
        sf2 *= sc2 / (sf2 + sc2);
    }
    const float rr = fr - ar;
    const float sig = sqrtf(tilt_var(s));
    const float k0 = clampf(0.08f + 0.5f * sq(fmaxf(sig - 2.5f * DEG, 0.0f) / (4.0f * DEG)) +
                              2.0f * sqrtf(s->sig_b), 0.08f, 0.5f) *
                     sq(0.1f) / (sq(0.1f) + sq(fmaxf(sv - 0.1f, 0.0f)));
    const float kf = k0 * s->pf / (s->pf + sf2), kr = k0 * s->pr / (s->pr + sr2);
    const float k = fminf(kf, kr);
    const float res[2] = {kf * rf * u[0] - kr * rr * u[1], kf * rf * u[1] + kr * rr * u[0]};
    // In a turn, gyro scale error looks like bias: learn slowly there
    level_step(s, r, res, dt, (s->settled && fabsf(w) > 1.5f * DEG ? 0.1f : 1.0f) * bias_share(s, k, sig) * dt);

    if (fabsf(w) > 1.5f * DEG && s->gps_time > 60.0f && s->sig_yaw < 0.2f && s->v > 20.0f) {
        // In a turn a tilt error stays fixed in E while an accelerometer offset turns with the body.
        // Forward, a heading error looks the same, so that axis is left alone.
        s->acc_off[1] = clampf(s->acc_off[1] + 0.02f * dt * rr, -ACC_OFFSET_MAX, ACC_OFFSET_MAX);
    }

    // ---- error budget
    const float mm = sq(0.003f) + sq(k * sv / G0);
    if (s->pf > mm + sf2) {
        s->pf += 2.0f * kf * dt * (mm + sf2 - s->pf);
    }
    if (s->pr > mm + sr2) {
        s->pr += 2.0f * kr * dt * (mm + sr2 - s->pr);
    }
    s->pfr *= 1.0f - (kf + kr) * dt;
    bias_sigma_towards(s, fmaxf(BIAS_SIG_MIN, 0.25f * k * sqrtf(mm + fmaxf(sf2, sr2))), 0.25f * k * dt);
    s->gps_time += dt;

    // ---- airspeed to remember
    s->v += af * G0 * dt;
    if (fabsf(w) > 1.5f * DEG) {
        // Turning happens relative to the air, so this is airspeed whatever the wind
        const float kv = 0.1f * dt;
        s->v += kv * (clampf(G0 * ar / w, 0.0f, SPEED_MAX) - s->v);
        s->pv += 2.0f * kv * (sq(3.0f) - s->pv);
    } else {
        const float kv = (s->pv > sq(12.0f) || s->sig_yaw > 0.5f ? 0.5f : 0.01f) * dt;
        const float lim = sq(spd < 3.0f ? 1.0f : 8.0f);
        s->v += kv * (spd - s->v);
        s->pv += 0.05f * dt;
        if (s->pv > lim) {
            s->pv += 2.0f * kv * (lim - s->pv);
        }
    }
    s->v = clampf(s->v, 0.0f, SPEED_MAX);
    set_base(s, m->vel_ned, in, t);
}

// ---- 50 ms step -----------------------------------------------------------------------------

static void budget_growth(rob_t *s, float dt, float rate)
{
    // A bias fixed in the body goes round in a turn, so its effect stops growing
    const float grow = s->sig_b / sqrtf(1.0f + sq(40.0f * s->turn));
    const float lim = TILT_LOST * TILT_LOST;
    // Noise, and gyro scale and alignment errors of about 1 % for movements that last some seconds
    const float q = sq(0.006f * DEG) + 2.0f * sq(0.008f * rate);
    s->pf = fminf(s->pf + (2.0f * grow * sqrtf(s->pf) + q) * dt, lim);
    s->pr = fminf(s->pr + (2.0f * grow * sqrtf(s->pr) + q) * dt, lim);
    // The error stays in E while forward and right turn away from it
    const float a = s->turn * dt;
    // The accelerometer offset turns with the aircraft: the horizon that was levelled on it before the
    // turn is wrong by the difference, up to twice the offset on the opposite heading.
    if (s->pf + s->pr < 4.0f * sq(s->sig_acc)) {
        const float da = s->sig_acc * fabsf(a);
        s->pf += 2.0f * da * sqrtf(s->pf);
        s->pr += 2.0f * da * sqrtf(s->pr);
    }
    const float d = s->pf - s->pr;
    s->pf += 2.0f * a * s->pfr;
    s->pr -= 2.0f * a * s->pfr;
    s->pfr -= a * d;
    s->pf = fmaxf(s->pf, 1e-7f);
    s->pr = fmaxf(s->pr, 1e-7f);
    const float m = sqrtf(s->pf * s->pr);
    s->pfr = clampf(s->pfr, -m, m);

    s->sig_b += BIAS_WALK * dt / 10.0f;
    s->sig_bz += BIAS_WALK * dt / 10.0f;
    s->sig_yaw = fminf(s->sig_yaw + s->sig_bz * dt, PI_F);
}

static void update_mode(rob_t *s)
{
    if (!s->running || !s->settled) {
        s->mode = AHRS_ALIGN;
        return;
    }
    const float sig = tilt_sigma(s);
    const bool data_bad = s->bad_time > BAD_FAIL_S || (s->lost_time > 0.0f && s->good_time < GOOD_CLEAR_S);
    if (!isfinite(sig) || data_bad || sig > (s->mode == AHRS_FAIL ? SHOW_AGAIN : SHOW_FAIL)) {
        s->mode = AHRS_FAIL;
        return;
    }
    s->lost_time = 0.0f;
    s->mode = gps_fresh(s) && s->base_ok ? AHRS_INS : AHRS_DEGRADED;
}

static void block_step(rob_t *s)
{
    const float dt = s->bt;
    float r[3][3] = {0}, f[3] = {0}, g[3] = {0}, a[3] = {0};
    q_matrix(s->q, r);
    for (int i = 0; i < 3; i++) {
        f[i] = s->sum_f[i] / dt;
        g[i] = s->sum_g[i] / dt;
        a[i] = s->sum_a[i] / dt;
        s->acc_lp[i] += dt / 1.0f * (a[i] - s->acc_lp[i]);
        s->w_g[i] += s->sum_g[i];
        s->w_a[i] += s->sum_a[i];
        s->w_min[i] = fminf(s->w_min[i], g[i]);
        s->w_max[i] = fmaxf(s->w_max[i], g[i]);
        s->vint[i] += G0 * s->sum_f[i];
    }
    s->vint[2] += G0 * dt;
    s->t += dt;
    s->bt = 0.0f;
    memset(s->sum_f, 0, sizeof(s->sum_f));
    memset(s->sum_g, 0, sizeof(s->sum_g));
    memset(s->sum_a, 0, sizeof(s->sum_a));

    s->wt += dt;
    if (s->wt >= 1.0f) {
        rest_window(s);
        window_restart(s);
    }

    if (s->running) {
        s->run_time += dt;
        const float w[3] = {g[0] - s->bias[0], g[1] - s->bias[1], g[2] - s->bias[2]};
        s->turn = r[2][0] * w[0] + r[2][1] * w[1] + r[2][2] * w[2];
        s->turn_int += s->turn * dt;
        s->rate_max = fmaxf(s->rate_max, norm3(w));
        budget_growth(s, dt, norm3(w));
        if (!gps_fresh(s)) {
            s->gps_time = 0.0f;
            s->base_ok = false;
            level_free(s, r, f, dt);
        }
        if (s->still >= 4 && s->mode != AHRS_FAIL && s->pv < 4.0f) {
            const float res[2] = {f[0], f[1]}; // at rest there is nothing to wait for
            level_step(s, r, res, 0.2f * dt, 0.0f);
            const float p0 = sq(0.2f * DEG);
            s->pf += 0.4f * dt * (p0 - s->pf);
            s->pr += 0.4f * dt * (p0 - s->pr);
        }
        mag_block(s, r, dt);
        if (!s->settled && s->run_time > 30.0f && tilt_sigma(s) < 2.0f * DEG && s->sig_b < 0.15f * DEG &&
            s->sig_bz < 0.25f * DEG) {
            s->settled = true; // aligned in motion with GPS
        }
    }

    // History for the late GPS fixes, kept near zero so that float stays precise
    if (s->t > 500.0f || fabsf(s->vint[0]) + fabsf(s->vint[1]) + fabsf(s->vint[2]) > 2000.0f) {
        const float t0 = s->t;
        const float v0[3] = {s->vint[0], s->vint[1], s->vint[2]};
        for (int k = 0; k < HIST; k++) {
            s->h[k].t -= t0;
            for (int i = 0; i < 3; i++) {
                s->h[k].i[i] -= v0[i];
            }
        }
        s->base_t -= t0;
        for (int i = 0; i < 3; i++) {
            s->base_i[i] -= v0[i];
        }
        s->t = 0.0f;
        memset(s->vint, 0, sizeof(s->vint));
    }
    s->h[s->hi].t = s->t;
    memcpy(s->h[s->hi].i, s->vint, sizeof(s->vint));
    s->hi = (s->hi + 1) % HIST;
    s->hn = s->hn < HIST ? s->hn + 1 : HIST;

    update_mode(s);
}

// ---- Input ----------------------------------------------------------------------------------

// Some rotation went unmeasured for dt seconds
static void lose(rob_t *s, float dt, float change)
{
    const float rate = 4.0f * DEG + 0.4f * norm3(s->use_gyro) + 0.5f * change;
    add_tilt_var(s, sq(rate * dt) + 2.0f * rate * dt * sqrtf(s->pf));
    s->sig_yaw = fminf(s->sig_yaw + rate * dt, PI_F);
    s->still = 0;
}

static bool sample_ok(rob_t *s, const ahrs_imu_t *m, float dt)
{
    if (!finite3(m->gyro) || !finite3(m->acc)) {
        return false;
    }
    bool stuck_g = true, stuck_a = true, one = false;
    for (int i = 0; i < 3; i++) {
        s->same_g[i] = m->gyro[i] == s->last_gyro[i] ? s->same_g[i] + dt : 0.0f;
        s->same_a[i] = m->acc[i] == s->last_acc[i] ? s->same_a[i] + dt : 0.0f;
        s->last_gyro[i] = m->gyro[i];
        s->last_acc[i] = m->acc[i];
        stuck_g = stuck_g && s->same_g[i] > STUCK_ALL_S;
        stuck_a = stuck_a && s->same_a[i] > STUCK_ALL_S;
        one = one || s->same_g[i] > STUCK_ONE_S || s->same_a[i] > STUCK_ONE_S;
        if (fabsf(m->gyro[i]) > 40.0f || fabsf(m->acc[i]) > 40.0f) {
            return false; // not a number this sensor can produce
        }
    }
    // No aircraft changes its rate by 250 deg/s, or its load by 5 g, within one sample. If the value
    // stays, it is real after all.
    if (s->good_time > 0.05f || s->bad_time > 0.0f) {
        for (int i = 0; i < 3 && s->bad_time < 0.01f; i++) {
            if (fabsf(m->gyro[i] - s->use_gyro[i]) > 250.0f * DEG || fabsf(m->acc[i] - s->use_acc[i]) > 5.0f) {
                return false;
            }
        }
    }
    return !stuck_g && !stuck_a && !one;
}

static void robust_imu(void *p, const ahrs_imu_t *m)
{
    rob_t *s = p;
    float dt = m->dt;
    if (!(dt > 0.0f)) {
        return; // repeated or reordered sample (or NaN): it carries no time, the next one does
    }
    dt = fminf(dt, 10.0f);
    s->silent = 0;
    s->acc_cal = m->acc_calibrated;
    s->fix_age += dt;
    s->mag_age += dt;

    const bool ok = sample_ok(s, m, dt);
    if (!ok || dt > DT_MAX) {
        // Missing time: assume the last known rate, and budget for being wrong about it
        float change = 0.0f;
        if (ok) {
            // The rate after the gap is known too: use the mean of both
            const float d[3] = {m->gyro[0] - s->use_gyro[0], m->gyro[1] - s->use_gyro[1], m->gyro[2] - s->use_gyro[2]};
            change = fminf(norm3(d), 3.0f);
            for (int i = 0; i < 3; i++) {
                s->use_gyro[i] += 0.5f * d[i];
            }
        }
        lose(s, dt, change);
        s->ref_ok = s->ref_ok && dt < 0.1f;
        s->bad_time += dt;
        s->good_time = 0.0f;
        if (s->bad_time > BAD_FAIL_S) {
            s->lost_time += dt;
            s->base_ok = false;
            s->hn = 0;
            if (s->bad_time > GAP_LOST_S) {
                set_tilt_var(s, sq(TILT_LOST));
                s->sig_yaw = PI_F;
            }
            update_mode(s);
        }
        if (!ok) {
            dt = fminf(dt, DT_MAX);
        } else {
            dt = fminf(dt, GAP_LOST_S);
        }
    } else {
        s->bad_time = 0.0f;
        s->good_time = fminf(s->good_time + dt, 10.0f);
        memcpy(s->use_gyro, m->gyro, sizeof(s->use_gyro));
        memcpy(s->use_acc, m->acc, sizeof(s->use_acc));
        for (int i = 0; i < 3; i++) {
            if (fabsf(m->gyro[i]) > GYRO_SAT) {
                add_tilt_var(s, sq(200.0f * DEG * dt) + 2.0f * 200.0f * DEG * dt * sqrtf(s->pf));
                s->sig_yaw = fminf(s->sig_yaw + 200.0f * DEG * dt, PI_F);
            }
        }
        if (isfinite(m->temp_c) && m->temp_c > -60.0f && m->temp_c < 120.0f) {
            if (!s->temp_ok) {
                s->temp_ref = s->temp = m->temp_c;
                s->temp_ok = true;
            }
            // Every quarter degree away from where the bias was learned makes it less certain
            s->temp += 0.002f * (m->temp_c - s->temp);
            const float d = fabsf(s->temp - s->temp_ref);
            if (d > 0.25f) {
                s->sig_b += BIAS_TEMP * d;
                s->sig_bz += BIAS_TEMP * d;
                s->temp_ref = s->temp;
            }
        }
    }

    float f[3] = {0.0f, 0.0f, -1.0f}; // E; what gravity alone gives, for samples without data
    if (s->running) {
        float *q = s->q;
        const float h = 0.5f * dt;
        const float x = (s->use_gyro[0] - s->bias[0]) * h;
        const float y = (s->use_gyro[1] - s->bias[1]) * h;
        const float z = (s->use_gyro[2] - s->bias[2]) * h;
        // Series of cos and sin(h)/h: exact to float precision for these small angles
        const float n2 = x * x + y * y + z * z;
        const float c = 1.0f - 0.5f * n2 + n2 * n2 * (1.0f / 24.0f);
        const float k = 1.0f - n2 * (1.0f / 6.0f) + n2 * n2 * (1.0f / 120.0f);
        const float a0 = q[0], a1 = q[1], a2 = q[2], a3 = q[3];
        q[0] = a0 * c - (a1 * x + a2 * y + a3 * z) * k;
        q[1] = a1 * c + (a0 * x + a2 * z - a3 * y) * k;
        q[2] = a2 * c + (a0 * y - a1 * z + a3 * x) * k;
        q[3] = a3 * c + (a0 * z + a1 * y - a2 * x) * k;
        q_normalize(q);
    }
    if (ok) {
        const float a[3] = {m->acc[0] - s->acc_off[0], m->acc[1] - s->acc_off[1], m->acc[2]};
        const bool sat = fabsf(a[0]) > ACC_SAT || fabsf(a[1]) > ACC_SAT || fabsf(a[2]) > ACC_SAT;
        if (s->running && !sat) {
            float r[3][3] = {0};
            q_matrix(s->q, r);
            to_earth(r, a, f);
        }
        for (int i = 0; i < 3; i++) {
            s->sum_g[i] += m->gyro[i] * dt;
            s->sum_a[i] += m->acc[i] * dt;
        }
    } else {
        for (int i = 0; i < 3; i++) {
            s->sum_g[i] += s->use_gyro[i] * dt;
            s->sum_a[i] += s->use_acc[i] * dt;
        }
    }
    for (int i = 0; i < 3; i++) {
        s->sum_f[i] += f[i] * dt;
    }
    s->bt += dt;
    if (s->bt >= BLOCK_S) {
        block_step(s);
    }
}

// The engine has no clock of its own. If the IMU stops, the compass still tells that time passes.
static void imu_watchdog(rob_t *s)
{
    if (s->silent < SILENT_MAX) {
        s->silent++;
    } else if (s->mode != AHRS_ALIGN) {
        s->mode = AHRS_FAIL;
    }
}

static void robust_mag(void *p, const ahrs_mag_t *m)
{
    rob_t *s = p;
    imu_watchdog(s);
    if (!finite3(m->field)) {
        return;
    }
    const float n = norm3(m->field);
    if (n < 0.02f || n > 4.0f) {
        return;
    }
    // Light smoothing, 50 ms
    const float k = s->mag_seen && s->mag_age < 0.2f ? 0.25f : 1.0f;
    for (int i = 0; i < 3; i++) {
        s->mag[i] += k * (m->field[i] - s->mag[i]);
        s->w_m[i] += m->field[i];
    }
    s->w_mn++;
    s->mag_seen = true;
    s->mag_age = 0.0f;
}

// The position is passed on, not filtered, so at least it must agree with its own velocity
static void check_position(rob_t *s, const ahrs_gnss_t *m, float dt)
{
    const float per_deg = 6371000.0f * DEG;
    const float cl = fmaxf(cosf((float)m->lat_deg * DEG), 0.01f);
    if (s->silent > 2) {
        s->ref_ok = false; // the IMU is the clock; without it the distance flown is unknown
    }
    s->ref_wait += dt;
    s->ref_lat += (double)(m->vel_ned[0] * dt / per_deg);
    s->ref_lon += (double)(m->vel_ned[1] * dt / (per_deg * cl));
    const float n = (float)(m->lat_deg - s->ref_lat) * per_deg;
    const float e = (float)(m->lon_deg - s->ref_lon) * per_deg * cl;
    const float lim = 10.0f + 5.0f * m->pos_sigma_m + s->ref_wait;
    s->pos_ok = !s->ref_ok || dt > 1.5f || n * n + e * e < lim * lim || s->ref_wait > POS_DOUBT_S;
    if (s->pos_ok) {
        s->ref_lat = m->lat_deg;
        s->ref_lon = m->lon_deg;
        s->ref_wait = 0.0f;
        s->ref_ok = true;
    }
}

static void robust_gnss(void *p, const ahrs_gnss_t *m)
{
    rob_t *s = p;
    if (!m->valid || !finite3(m->vel_ned) || !isfinite(m->alt_m) || !isfinite(m->lat_deg) || !isfinite(m->lon_deg) ||
        !(m->age_s >= 0.0f && m->age_s < 0.9f) || !(m->vel_sigma_mps >= 0.0f && m->vel_sigma_mps < 3.0f) ||
        !(m->pos_sigma_m >= 0.0f && m->pos_sigma_m < 200.0f) || norm3(m->vel_ned) > 200.0f ||
        fabs(m->lat_deg) > 89.0 || fabs(m->lon_deg) > 360.0) {
        return;
    }
    // Frozen receiver: an old value repeated
    if (m->lat_deg == s->fix.lat_deg && m->lon_deg == s->fix.lon_deg && gps_speed(s) > 0.5f &&
        // NOLINTNEXTLINE(bugprone-suspicious-memory-comparison): same bits = frozen
        memcmp(m->vel_ned, s->fix.vel_ned, sizeof(m->vel_ned)) == 0) {
        return;
    }
    check_position(s, m, s->fix_age);
    s->fix = *m;
    s->fix_age = 0.0f;
    if (s->running) {
        level_gnss(s, m);
        return;
    }
    // Power-up in motion: start from the smoothed accelerometer and the GPS track, and show nothing
    // until the observer has settled. Without GPS the engine waits for rest or steady straight flight.
    if (gps_speed(s) > 15.0f && s->good_time > 3.0f && norm3(s->acc_lp) > 0.7f) {
        level_from(s, s->acc_lp);
        memset(s->bias, 0, sizeof(s->bias));
        start_running(s);
        set_tilt_var(s, sq(20.0f * DEG));
        s->sig_b = s->sig_bz = 1.0f * DEG;
        s->yaw_off = atan2f(m->vel_ned[1], m->vel_ned[0]);
        s->sig_yaw = 0.3f;
        s->v = gps_speed(s);
        s->pv = sq(12.0f);
    }
}

static void robust_get(const void *p, ahrs_output_t *o)
{
    const rob_t *s = p;
    memset(o, 0, sizeof(*o));
    o->mode = s->mode;
    // Turn E to north; without a known heading this is only a relative angle
    const float c = cosf(0.5f * s->yaw_off), z = sinf(0.5f * s->yaw_off);
    const float *q = s->q;
    o->q[0] = c * q[0] - z * q[3];
    o->q[1] = c * q[1] - z * q[2];
    o->q[2] = c * q[2] + z * q[1];
    o->q[3] = c * q[3] + z * q[0];
    memcpy(o->gyro_bias, s->bias, sizeof(o->gyro_bias));
    o->tilt_sigma_deg = s->running ? fminf(tilt_sigma(s) / DEG, 90.0f) : 90.0f;
    o->heading_sigma_deg = fminf(s->sig_yaw / DEG, 180.0f);
    const bool shown = s->mode == AHRS_DEGRADED || s->mode == AHRS_INS;
    o->heading_valid = shown && s->sig_yaw < HEADING_OK;
    if (gps_fresh(s) && s->pos_ok) {
        o->nav_valid = true;
        // Carry the fix forward to now at constant velocity
        const float age = s->fix.age_s + s->fix_age;
        const float cl = fmaxf(cosf((float)s->fix.lat_deg * DEG), 0.01f);
        o->lat_deg = s->fix.lat_deg + (double)(s->fix.vel_ned[0] * age * (1.0f / (6371000.0f * DEG)));
        o->lon_deg = s->fix.lon_deg + (double)(s->fix.vel_ned[1] * age / (6371000.0f * DEG * cl));
        o->alt_m = s->fix.alt_m - s->fix.vel_ned[2] * age;
        o->pos_sigma_m = s->fix.pos_sigma_m + 0.5f + 2.0f * age * age;
        memcpy(o->vel_ned, s->fix.vel_ned, sizeof(o->vel_ned));
    }
}

_Static_assert(_Alignof(rob_t) <= 8, "the caller aligns the state to 8 bytes");

const ahrs_engine_t ahrs_engine_robust = {
    .name = "robust",
    .state_size = sizeof(rob_t),
    .init = robust_init,
    .imu = robust_imu,
    .mag = robust_mag,
    .gnss = robust_gnss,
    .get = robust_get,
};

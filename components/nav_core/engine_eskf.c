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
#include <math.h>
#include <string.h>

#include "engine_eskf.h"

#define PI_F 3.14159265f
#define DEG (PI_F / 180.0f)
#define G0 9.80665f

enum { PHI = 0, VEL = 3, POS = 6, BG = 9, BA = 12, WND = 15, DEC = 17, TC = 18, NX = 21 };
#define ALL_STATES ((1u << NX) - 1u)

// ---- Sensor model ----
#define GYRO_SAT (495.0f * DEG)      // the driver runs +-500 deg/s and +-16 g
#define ACC_SAT 15.8f                // g
#define GYRO_ND (5.0e-3f * DEG)      // rad/s/rtHz, data sheet 3.8 with margin
#define ACC_ND (1.0e-4f * G0)        // m/s2/rtHz
#define GYRO_SCALE_ERR 0.011f        // scale error and misalignment (0.5 deg), share of the rate
#define GYRO_SCALE_TAU 4.0f          // s over which that error acts in one direction
#define BG_WALK (1.5e-3f * DEG)      // rad/s/rts
#define BG_PER_K (0.020f * DEG)      // rad/s per degree Celsius, 1 sigma; data sheet 0.010 is only typical
#define GYRO_PER_G (0.05f * DEG)     // rad/s per g, assumed
#define BA_WALK (1.0e-4f * G0)
#define BA_PER_K (1.5e-4f * G0)
#define BA_SIGMA0 (0.020f * G0)
#define LEVER_ARM 0.5f               // m, GPS antenna to IMU: not told to the engine
#define SENSOR_AXES (0.45f * DEG)    // sensor axes against the airframe: no measurement shows this
#define HARD_IRON_SIGMA 0.25f        // gauss per axis, uncalibrated
#define WIND_SIGMA 8.0f              // m/s per axis
#define WIND_TAU 1800.0f             // s

// ---- Timing ----
#define COV_DIV 4                    // samples per covariance step
#define HIST_N 64                    // one entry per covariance step: 0.6 s, for GPS latency
#define BRIDGE_S 1.2f                // longest loss of IMU data that the filter carries over
#define COAST_S 30.5f                // 30 s, plus the time in which the next fix was due
#define GNSS_FRESH_S 1.0f

// ---- Limits for the output ----
#define TILT_FAIL_DEG 8.0f           // sigma; above this the attitude is not shown
#define TILT_OK_DEG 5.0f             // sigma to show it again
#define HEADING_VALID_DEG 15.0f
#define DECLINATION_SIGMA (6.0f * DEG) // unknown to this engine until GPS manoeuvres show it

typedef enum { PH_ALIGN, PH_RUN, PH_FAULT } phase_t;

typedef struct {
    float v[3], p[3], w;          // w: size of the body rate
    uint32_t t_us;
} hist_t;

typedef struct { // a GPS fix, to compare the next one with
    double lat, lon;
    float v[3];
    uint32_t t_us;                // time of measurement
    bool set;
} fix_t;

typedef struct { // sums over a window, for rest detection and alignment
    uint32_t n;
    float t;
    float g[3], a[3], g2, a2;     // sums relative to the first sample, to keep precision
    float g0[3], a0[3];
} win_t;

typedef struct {
    phase_t phase;
    bool settle_free;             // settling without GPS after a fault
    bool settling;                // aligned in motion, not yet accurate enough to show
    bool tilt_bad;                // tilt sigma was above the limit
    bool yaw_gps;                 // azimuth of the frame is proved by GPS
    bool pos_on;                  // position is being estimated

    // nominal state
    float q[4], v[3], p[3], bg[3], ba[3], wind[2], dec, tc[3];
    float temp, dtemp;            // filtered temperature, and how far it is from the reference of bg
    float P[NX][NX];
    float dx[NX];

    // mean propagation
    float C[3][3];                // body to nav, follows q
    float th_prev[3], dv_prev[3]; // previous increments, for coning and sculling
    float rate;                   // rad/s, present size
    float w_lp[3], f_lp[3];       // body rate and specific force, 0.5 s low pass
    // sums since the last covariance step
    float cC[3][3], cf[3], cT, cw2, extra_phi, extra_v;
    uint32_t tick, t_us;
    float run_t;

    // input checks
    float last_g[3], last_a[3], temp_ref, temp_step;
    bool have_last, have_temp;
    uint16_t same[6];
    float bad_t, good_t;
    uint16_t bad_dt;
    float gvar, avar;             // sample-to-sample noise variance per axis

    // rest detection and alignment
    win_t win, half;
    win_t block;
    float still_g[3], still_a[3];
    uint32_t still_n, quiet_n, silent_n;
    bool moved;                   // since we were last known to stand
    bool still;
    bool at_rest;
    bool have_bg;                 // bg holds a value from before a fault
    float mw0[3], mw1[3];         // compass at the start and the end of the window
    uint16_t mw0_n, mw1_n;

    // GPS
    bool have_origin;
    double lat0, lon0;
    float alt0, m_per_deg_n, m_per_deg_e;
    ahrs_gnss_t gps;              // last good one
    float gps_age, aid_age;       // since last good message, since last accepted aiding
    uint16_t gps_same;
    fix_t fix_ok, fix_odd;        // last fix that was used, and last one that was held back
    uint32_t odd_t_us;            // start of the unbroken row of fixes held back
    float rej_v_t, rej_p_t;
    float rej_dv[3];
    bool rej_v_set;
    float nis;                    // low-passed normalised innovation of GPS velocity
    // in-motion alignment window
    float mo_f[3], mo_w[3], mo_w2, mo_t, mo_v[3];
    bool mo_on;
    float settle_t;

    // yaw from velocity changes: INS against GPS
    bool ym_on;
    float ym_vi[3], ym_vg[3], ym_w, ym_t, ym_A, ym_B, ym_I, ym_G, ym_S;
    float track_t;

    bool airborne;
    float al_load;                // |f| at an alignment without GPS, g; 0 = confirmed
    int al_low;                   // windows with less load than that
    bool acc_cal;
    int unseen;                   // compass and GPS messages since the last IMU sample, GPS counts 10
    float vcruise;
    bool vcruise_ok;
    float aoa;                    // angle of attack times speed squared, per g of lift
    uint32_t aoa_n;

    // magnetometer
    float ms[3];
    uint16_t ms_n, m_same;
    uint8_t mag_n;                // compass means since the last heading step
    float m_last[3], mag_age, mag_t;
    float hb[3], Pb[3][3];        // compass offset, body axes
    int hb_n;                     // turns of 40 degrees that agreed on it
    bool anc_on;
    float anc_m[3], anc_C[3][3], anc_t;
    float field, dip_down;        // learned total field and its down part
    bool field_ok;
    float yoff, yoff_var, yoff_abs; // heading = frame azimuth + yoff while !yaw_gps
    float ydrift, ydrift_var, ydrift_cov; // rate of yoff (gyro bias about down), variance, covariance with yoff
    bool yoff_on, dec_on;
    float mag_rej_t;

    hist_t h[HIST_N];
    uint32_t hn;
} eskf_t;

_Static_assert(sizeof(eskf_t) < 6144, "engine state is larger than planned");

// ---------------------------------------------------------------- small maths

static float sq(float x)
{
    return x * x;
}

static float clampf(float x, float lo, float hi)
{
    return x < lo ? lo : x > hi ? hi : x;
}

static float wrap_pi(float a)
{
    while (a > PI_F) {
        a -= 2.0f * PI_F;
    }
    while (a < -PI_F) {
        a += 2.0f * PI_F;
    }
    return a;
}

static void cross(const float a[3], const float b[3], float o[3])
{
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
}

static float norm3(const float a[3])
{
    return sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
}

static bool finite3(const float a[3])
{
    return isfinite(a[0]) && isfinite(a[1]) && isfinite(a[2]);
}

static void q_to_c(const float q[4], float C[3][3])
{
    const float w = q[0], x = q[1], y = q[2], z = q[3];
    C[0][0] = 1.0f - 2.0f * (y * y + z * z);
    C[0][1] = 2.0f * (x * y - w * z);
    C[0][2] = 2.0f * (x * z + w * y);
    C[1][0] = 2.0f * (x * y + w * z);
    C[1][1] = 1.0f - 2.0f * (x * x + z * z);
    C[1][2] = 2.0f * (y * z - w * x);
    C[2][0] = 2.0f * (x * z - w * y);
    C[2][1] = 2.0f * (y * z + w * x);
    C[2][2] = 1.0f - 2.0f * (x * x + y * y);
}

static void q_mul(const float a[4], const float b[4], float o[4])
{
    const float r[4] = {
        a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3],
        a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2],
        a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1],
        a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0],
    };
    const float k = 1.0f / sqrtf(r[0] * r[0] + r[1] * r[1] + r[2] * r[2] + r[3] * r[3]);
    for (int i = 0; i < 4; i++) {
        o[i] = r[i] * k;
    }
}

static void q_exp(const float v[3], float o[4])
{
    const float n2 = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
    float c = 0.0f, s = 0.0f;
    if (n2 < 0.01f) { // series: exact to float precision for less than 0.1 rad
        c = 1.0f - n2 * (0.125f - n2 * (1.0f / 384.0f));
        s = 0.5f - n2 * (1.0f / 48.0f - n2 * (1.0f / 3840.0f));
    } else {
        const float n = sqrtf(n2);
        c = cosf(0.5f * n);
        s = sinf(0.5f * n) / n;
    }
    o[0] = c;
    o[1] = v[0] * s;
    o[2] = v[1] * s;
    o[3] = v[2] * s;
}

static void set_attitude(eskf_t *s, float roll, float pitch, float yaw)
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

static void p_zero(eskf_t *s, int i0, int n)
{
    for (int i = i0; i < i0 + n; i++) {
        for (int j = 0; j < NX; j++) {
            s->P[i][j] = s->P[j][i] = 0.0f;
        }
    }
}

static void p_set(eskf_t *s, int i0, int n, float var)
{
    p_zero(s, i0, n);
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
static void cov_predict(eskf_t *s)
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
static float fuse(eskf_t *s, const float h[NX], float z, float var, uint32_t mask, float gate)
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
static void inject(eskf_t *s)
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
static void rotate_frame(eskf_t *s, float a)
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
    s->ym_on = false;
    s->anc_on = false;
}

// ---------------------------------------------------------------- measurements

static float tilt_var(const eskf_t *s)
{
    // Larger eigenvalue of the horizontal 2x2 block: the worst direction
    const float a = s->P[0][0], b = s->P[1][1], c = s->P[0][1];
    return 0.5f * (a + b + sqrtf(sq(a - b) + 4.0f * c * c));
}

// Rows of "velocity through the air in body axes" (or over the ground: with_wind false)
static void body_velocity_row(const eskf_t *s, int axis, const float u[3], bool with_wind, float h[NX])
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
    fuse(s, h, z, var, ALL_STATES, 0.0f);
}

// The aeroplane moves along its nose, at a usual airspeed.
static void fuse_motion_rule(eskf_t *s, float interval)
{
    const float n = norm3(s->f_lp) / G0;
    if (n > 2.5f || n < 0.3f) {
        return;
    }
    const bool gps = s->gps_age < GNSS_FRESH_S;
    const float wu[3] = {s->v[0] - s->wind[0], s->v[1] - s->wind[1], s->v[2]};
    float h[NX] = {0};
    // In the air or on the ground: with GPS by its speed, else by our own when that is certain enough
    const float est = norm3(wu);
    if (s->at_rest || (gps && norm3(s->gps.vel_ned) < 12.0f)) {
        s->airborne = false;
    } else if (est > 24.0f || (gps && norm3(s->gps.vel_ned) > 25.0f)) {
        s->airborne = true;
    } else if (est < 10.0f && s->P[VEL][VEL] + s->P[VEL + 1][VEL + 1] < sq(8.0f)) {
        s->airborne = false;
    }
    const bool air = s->airborne;
    const float u[3] = {air ? wu[0] : s->v[0], air ? wu[1] : s->v[1], s->v[2]};
    float ub[3] = {0};
    for (int i = 0; i < 3; i++) {
        ub[i] = s->C[0][i] * u[0] + s->C[1][i] * u[1] + s->C[2][i] * u[2];
    }
    const float speed = air ? fmaxf(norm3(u), 25.0f) : norm3(u);
    // Side force shows a slip and its direction: 0.01 to 0.03 g per degree, depending on aeroplane and speed
    const float side = air ? s->f_lp[1] / G0 : 0.0f;
    body_velocity_row(s, 1, u, air, h);
    fuse_rule(s, h, -speed * side - ub[1], 0.5f + speed * (0.025f + 0.7f * fabsf(side)), 8.0f, interval);

    // With GPS the vertical rule would only pull pitch towards the flight path, wrong by the angle of
    // attack. Without GPS it is needed, with that angle as learned: it goes with lift / speed squared.
    if (gps && s->yaw_gps) {
        if (air && speed > 25.0f && fabsf(n - 1.0f) < 0.15f && tilt_var(s) < sq(1.5f * DEG)) {
            const float k = ub[2] * speed / n;
            s->aoa_n += s->aoa_n < 1000;
            s->aoa += (k - s->aoa) * fmaxf(interval / 60.0f, 1.0f / (float)s->aoa_n);
        }
    } else {
        const bool known = s->aoa_n > 60;
        const float wz = known && air ? s->aoa * n / speed : 0.0f;
        body_velocity_row(s, 2, u, air, h);
        const float spread = (known ? 0.02f : 0.05f) + 0.06f * fabsf(n - 1.0f);
        fuse_rule(s, h, wz - ub[2], 0.5f + speed * spread, 60.0f, interval);
        // Only the usual airspeed keeps the forward velocity, and so the pitch, bounded
        float mean = 0.0f, sig = 20.0f;
        if (air) {
            mean = s->vcruise_ok ? s->vcruise : 48.0f;
            sig = s->vcruise_ok ? 0.05f * mean + 8.0f : 20.0f;
        }
        body_velocity_row(s, 0, u, air, h);
        fuse_rule(s, h, mean - ub[0], sig, 60.0f, interval);
    }
    inject(s);
}

static void fuse_vel_component(eskf_t *s, int i, float z, float var)
{
    float h[NX] = {0};
    h[VEL + i] = 1.0f;
    fuse(s, h, z - s->v[i], var, ALL_STATES, 0.0f);
}

static void reset_velocity(eskf_t *s, const float v[3], float var)
{
    for (int i = 0; i < 3; i++) {
        const float d = v[i] - s->v[i];
        s->v[i] = v[i];
        for (int k = 0; k < HIST_N; k++) {
            s->h[k].v[i] += d;
        }
    }
    p_set(s, VEL, 3, var);
    s->ym_on = false;
}

static void reset_position(eskf_t *s, const float p[3], float var)
{
    for (int i = 0; i < 3; i++) {
        const float d = p[i] - s->p[i];
        s->p[i] = p[i];
        for (int k = 0; k < HIST_N; k++) {
            s->h[k].p[i] += d;
        }
    }
    p_set(s, POS, 3, var);
    s->pos_on = true;
}

// Give the azimuth of the frame up. Heading then comes from the compass only, tilt is unaffected.
static void yaw_release(eskf_t *s)
{
    s->yaw_gps = false;
    s->ym_on = false;
    s->ym_A = s->ym_B = s->ym_I = s->ym_G = s->ym_S = 0.0f;
    s->track_t = 0.0f;
    p_set(s, PHI + 2, 1, sq(0.5f * DEG));
    p_set(s, DEC, 1, sq(DECLINATION_SIGMA));
    s->dec_on = false;
    s->yoff_on = false;
}

// ---------------------------------------------------------------- alignment and rest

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
    s->run_t = 0.0f;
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
    p_set(s, BA, 3, sq(BA_SIGMA0));
    p_set(s, WND, 2, sq(WIND_SIGMA));
    p_set(s, TC, 3, sq(BG_PER_K)); // the learned value stays, but without a claim to be right
    yaw_release(s);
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
        fuse(s, h, 0.0f, sq(sigma), ALL_STATES, 0.0f);
    }
    memset(s->dx, 0, sizeof(s->dx));
}

static bool gps_fresh(const eskf_t *s)
{
    return s->gps_age < GNSS_FRESH_S;
}

static float gps_speed(const eskf_t *s)
{
    return norm3(s->gps.vel_ned);
}

// Try to align at rest. Gyro offset and a steady turn look the same to the IMU, so a large mean rate
// is believed to be an offset only when something else says that we are not turning.
static void static_align(eskf_t *s, const float g[3], const float a[3], float dt)
{
    if (gps_fresh(s) && gps_speed(s) > 1.5f) {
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
    const bool gps_rest = gps_fresh(s);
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
    set_attitude(s, atan2f(-am[1], -am[2]), atan2f(am[0], sqrtf(sq(am[1]) + sq(am[2]))), yaw);
    memcpy(s->bg, gm, sizeof(s->bg));
    memset(s->ba, 0, sizeof(s->ba));
    memset(s->v, 0, sizeof(s->v));
    start_run(s);
    p_set(s, PHI, 2, sq(6.0f * DEG));
    p_set(s, PHI + 2, 1, sq(0.5f * DEG));
    p_set(s, BG, 3, sq(0.03f * DEG));
    p_set(s, VEL, 3, sq(silent || gps_rest ? 0.1f : 2.0f));
    s->moved = false;
    s->airborne = false;
    const float an[2] = {0.0f, 0.0f};
    fuse_levelling(s, an, 0.002f * G0 + 0.05f * as * G0);
    s->settling = false;
    s->have_bg = true;
    s->al_load = gps_rest || !s->acc_cal || mag < 1.005f ? 0.0f : mag;
    s->al_low = 0;
}

// Rest detection while running: gives zero-velocity and zero-rate updates.
static void rest_check(eskf_t *s, const float g[3], const float a[3], float dt)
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
    const bool gps = gps_fresh(s);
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
                       (!gps || gps_speed(s) < 0.4f);
    // Steady braking has constant readings too, but then our horizon and the accelerometer disagree
    float ah = 0.0f;
    for (int i = 0; i < 2; i++) {
        ah += sq(s->C[i][0] * am[0] + s->C[i][1] * am[1] + s->C[i][2] * am[2]);
    }
    const bool level = gps || ah < sq(0.015f) + 6.0f * tilt_var(s);
    if (sq(s->v[0]) + sq(s->v[1]) > 1.0f) {
        s->moved = true;
    }
    s->quiet_n = quiet && level ? s->quiet_n + 1 : 0;
    s->at_rest = false;
    // Gliding in calm air is just as silent: once moved and without GPS, ask for ten seconds of it
    if (s->quiet_n < (s->moved && !gps ? 20u : 2u)) {
        return;
    }
    const float zero[3] = {0.0f, 0.0f, 0.0f};
    // Is zero a likely value of our velocity? Squared distance in units of its own uncertainty
    const float a11 = s->P[VEL][VEL] + 0.05f, a22 = s->P[VEL + 1][VEL + 1] + 0.05f, a12 = s->P[VEL][VEL + 1];
    const float d2 = (a22 * sq(s->v[0]) - 2.0f * a12 * s->v[0] * s->v[1] + a11 * sq(s->v[1])) /
                     fmaxf(a11 * a22 - a12 * a12, 1e-6f);
    // Rolling steadily looks like rest to the IMU. With the engine running, constant readings prove zero
    // velocity only until we have moved for the first time; after that they prove only that we do not turn.
    // If we are believed to be moving, a long silence of the sensor can still prove us wrong.
    if (s->airborne && !gps) { // smooth air is just as quiet: neither speed nor turn is proved zero by it
        if (s->quiet_n < 240) {
            return;
        }
        s->airborne = false; // two minutes of it: landed
    }
    bool stands = gps || (d2 < 6.0f && (silent || !s->moved));
    s->silent_n = silent && !stands ? s->silent_n + 1 : 0;
    if (s->silent_n >= 40) {
        reset_velocity(s, zero, 1.0f);
        stands = true;
    }
    cov_predict(s);
    if (stands) {
        s->at_rest = true;
        s->moved = false;
        if (d2 > 12.0f || sq(s->v[2]) > 12.0f * (s->P[VEL + 2][VEL + 2] + 0.05f)) {
            // Our velocity is wrong by more than it can be, so something false got in (a GPS jump). As a
            // measurement, this error would be blamed on the attitude: start velocity again instead.
            reset_velocity(s, zero, sq(0.1f));
        }
        for (int i = 0; i < 3; i++) {
            fuse_vel_component(s, i, 0.0f, sq(0.03f));
        }
    }
    for (int i = 0; i < 3; i++) {
        float h[NX] = {0};
        h[BG + i] = 1.0f;
        h[TC + i] = s->dtemp;
        fuse(s, h, gm[i], sq(silent ? 0.01f * DEG : 0.02f * DEG), ALL_STATES, 0.0f);
    }
    inject(s);
}

// Alignment in flight. The horizontal acceleration is known from GPS; the nose is taken along the
// track, with the doubt that wind causes. The result stays hidden (ALIGN) until GPS has confirmed it.
static void motion_align(eskf_t *s)
{
    if (gps_speed(s) < 20.0f) {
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
    if (w2 > sq(5.0f * DEG) || vh2 < 225.0f) { // attitude changed too much for one mean value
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
    if (fabsf(pitch) > 0.8f || fabsf(roll) > 1.2f || fabsf(norm3(fb) - sqrtf(r * r + fy * fy)) > 0.1f * G0) {
        return;
    }
    const float turn = (v1[0] * v2[1] - v1[1] * v2[0]) / (vh2 * T);
    set_attitude(s, roll, pitch, atan2f(v2[1], v2[0]));
    for (int i = 0; i < 3; i++) {
        s->bg[i] = clampf(wb[i] - s->C[2][i] * turn, -10.0f * DEG, 10.0f * DEG);
    }
    memset(s->ba, 0, sizeof(s->ba));
    memcpy(s->v, v2, sizeof(s->v));
    start_run(s);
    p_set(s, PHI, 2, sq(10.0f * DEG));
    p_set(s, PHI + 2, 1, sq(40.0f * DEG));
    p_set(s, BG, 3, sq(0.7f * DEG));
    p_set(s, VEL, 3, sq(0.5f));
    float h[NX] = {0};
    body_velocity_row(s, 1, s->v, true, h);
    fuse(s, h, 0.0f, sq(1.0f + 0.04f * sqrtf(vh2)), ALL_STATES, 0.0f); // nose along track, within wind
    memset(s->dx, 0, sizeof(s->dx));
    fuse_levelling(s, an, 0.04f * G0);
    s->yaw_gps = true;
    s->settling = true;
    s->settle_t = 0.0f;
    s->have_bg = false;
}

// ---------------------------------------------------------------- IMU

static void fault(eskf_t *s)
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
static void recover(eskf_t *s)
{
    s->phase = PH_ALIGN;
    if (gps_fresh(s) || !s->have_bg) {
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
    p_set(s, PHI, 2, sq(30.0f * DEG));
    p_set(s, BG, 3, sq(0.05f * DEG));
    p_set(s, VEL, 3, sq(10.0f));
    s->settling = true;
    s->settle_free = true;
    s->settle_t = 0.0f;
}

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
static void heading_predict(eskf_t *s, float dt)
{
    if (!isfinite(s->yoff + s->yoff_var + s->ydrift + s->ydrift_var + s->ydrift_cov)) {
        s->yoff = s->yoff_var = s->ydrift = s->ydrift_var = s->ydrift_cov = 0.0f;
        s->yoff_on = false; // the horizon is not affected: only learn the heading again
        return;
    }
    if (s->at_rest) { // the gyro bias itself is measured now
        drift_restart(s);
    }
    s->yoff = wrap_pi(s->yoff + s->ydrift * dt);
    s->yoff_var += sq(0.02f * DEG) * dt + 2.0f * s->ydrift_cov * dt + s->ydrift_var * sq(dt);
    s->ydrift_cov += s->ydrift_var * dt;
    s->ydrift_var += sq(2.0f * BG_WALK) * dt;
    // Gyro scale error adds up in one direction through a turn
    s->yoff_var = sq(sqrtf(fmaxf(s->yoff_var, 0.0f)) + 0.007f * s->rate * dt);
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

static void init(void *ctx);

static void imu(void *ctx, const ahrs_imu_t *m)
{
    eskf_t *s = ctx;
    if (!isfinite(m->dt) || m->dt <= 1e-5f) {
        if (++s->bad_dt > 40) {
            fault(s);
        }
        return;
    }
    s->bad_dt = 0;
    s->unseen = 0;
    s->acc_cal = m->acc_calibrated;
    const float dt = fminf(m->dt, 1.0f);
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
            fault(s);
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
            fault(s);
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
            recover(s);
        }
        if (s->phase == PH_ALIGN) {
            for (int i = 0; i < 3; i++) {
                s->mo_f[i] += m->acc[i] * G0 * dt;
                s->mo_w[i] += m->gyro[i] * dt;
                s->mo_w2 += sq(m->gyro[i]) * dt;
            }
            s->mo_t += dt;
            static_align(s, m->gyro, m->acc, dt);
            return;
        }
        const float f[3] = {m->acc[0] * G0, m->acc[1] * G0, m->acc[2] * G0};
        propagate(s, m->gyro, f, dt);
        if (m->dt > 0.02f) { // samples were lost: the rate between them is not known
            s->extra_phi += sq((12.0f * DEG + 0.5f * s->rate) * m->dt);
            s->extra_v += sq(3.0f * m->dt);
        }
        rest_check(s, m->gyro, m->acc, dt);
    }

    s->run_t = fminf(s->run_t + dt, 1e6f);
    s->tick++;
    const uint32_t k = s->tick % (COV_DIV * 24);
    if (s->tick % COV_DIV == 0) {
        hist_t *h = &s->h[s->hn++ % HIST_N];
        memcpy(h->v, s->v, sizeof(h->v));
        memcpy(h->p, s->p, sizeof(h->p));
        h->w = s->rate;
        h->t_us = s->t_us;
        cov_predict(s);
    } else if (k == 2) { // between covariance steps, to spread the work
        cov_predict(s);
        if (!s->at_rest) {
            fuse_motion_rule(s, COV_DIV * 24 * dt);
        }
        if (s->yoff_on && !s->yaw_gps) {
            heading_predict(s, COV_DIV * 24 * dt);
        }
        const float sig = sqrtf(tilt_var(s)) / DEG;
        s->tilt_bad = s->tilt_bad ? sig > TILT_OK_DEG : sig > TILT_FAIL_DEG;
        if (s->settling) {
            s->settle_t += COV_DIV * 24 * dt;
            if (s->settle_free) {
                if (gps_fresh(s)) {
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
            p_zero(s, POS, 3);
        }
        if (s->yaw_gps && s->P[PHI + 2][PHI + 2] > sq(30.0f * DEG) && !s->settling) {
            yaw_release(s);
        }
        if (!isfinite(sig) || !finite3(s->v) || !isfinite(s->q[0]) || !finite3(s->bg) || !finite3(s->ba)) {
            init(s); // nothing in here can be trusted, and one NaN left behind would stay for ever
            fault(s);
        }
    }
}

// ---------------------------------------------------------------- GPS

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

// Frame azimuth from velocity changes. Needs an acceleration, but no assumption about slip or wind.
static void yaw_monitor(eskf_t *s, const float vi[3], const float vg[3], float rate, float interval)
{
    if (!s->ym_on) {
        memcpy(s->ym_vi, vi, sizeof(s->ym_vi));
        memcpy(s->ym_vg, vg, sizeof(s->ym_vg));
        s->ym_t = 0.0f;
        s->ym_w = rate;
        s->ym_on = true;
        return;
    }
    s->ym_t += interval;
    if (s->ym_t < 1.5f) {
        return;
    }
    if (s->ym_t < 4.0f) {
        const float ix = vi[0] - s->ym_vi[0], iy = vi[1] - s->ym_vi[1];
        const float gx = vg[0] - s->ym_vg[0], gy = vg[1] - s->ym_vg[1];
        const float var = 2.0f * sq(0.07f) + 0.02f + sq(LEVER_ARM) * (sq(rate) + sq(s->ym_w)) +
                          sq(G0 * s->ym_t) * fmaxf(sq(0.4f * DEG), 0.3f * tilt_var(s));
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
    }
    s->ym_on = false;
    yaw_monitor(s, vi, vg, rate, 0.0f); // start the next interval here
}

// Result of the monitor: angle to turn the frame, its sigma, and if the two velocities fit at all
static bool yaw_estimate(const eskf_t *s, float *angle, float *sigma)
{
    const float r = sqrtf(sq(s->ym_A) + sq(s->ym_B));
    if (s->ym_I < 1.0f || r < 1.0f) {
        return false;
    }
    *angle = atan2f(s->ym_B, s->ym_A);
    *sigma = 1.0f / sqrtf(s->ym_I);
    const float misfit = s->ym_I + s->ym_G - 2.0f * r;
    return misfit < 3.0f * s->ym_S + 6.0f && r > 0.8f * s->ym_I && r < 1.25f * s->ym_I;
}

static void yaw_adopt(eskf_t *s, float angle, float sigma, const float vg[3], const float pg[3], float pos_sigma)
{
    rotate_frame(s, angle);
    // Present velocity: GPS plus what happened since the measurement
    p_set(s, PHI + 2, 1, sq(sigma) + sq(1.0f * DEG));
    reset_velocity(s, vg, sq(0.3f));
    reset_position(s, pg, sq(pos_sigma + 1.0f));
    s->wind[0] = s->wind[1] = 0.0f;
    p_set(s, WND, 2, sq(WIND_SIGMA));
    s->ym_A = s->ym_B = s->ym_I = s->ym_G = s->ym_S = 0.0f;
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
    const float speed = gps_speed(s);
    const float rv = sq(fmaxf(m->vel_sigma_mps, 0.05f)) + sq(LEVER_ARM * rate);
    float hz[NX] = {0};
    hz[VEL + 2] = 1.0f;
    if (fuse(s, hz, vnow[2] - s->v[2], rv + 0.01f, ALL_STATES, 25.0f) > 25.0f) {
        // The only velocity that can be compared in any azimuth does not fit: use nothing of this fix.
        // If that lasts, it is ours that is wrong; start it again without a correction of the attitude.
        s->rej_v_t += interval;
        s->track_t = 0.0f;
        s->ym_on = false;
        if (s->rej_v_t > 2.0f) {
            p_set(s, VEL + 2, 1, 1.0f);
            s->v[2] = vnow[2];
            s->rej_v_t = 0.0f;
        }
        return;
    }
    s->rej_v_t = 0.0f;
    if (speed < 0.7f) { // standing: true in any azimuth
        fuse_vel_component(s, 0, 0.0f, sq(0.1f) + sq(speed));
        fuse_vel_component(s, 1, 0.0f, sq(0.1f) + sq(speed));
    }
    inject(s);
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
    s->track_t = speed > 25.0f ? s->track_t + interval : 0.0f;
    if (s->track_t > 15.0f) {
        // Flying straight, no acceleration to compare: take the track, with the doubt that wind gives
        const float ub = atan2f(s->C[1][0], s->C[0][0]);
        a = wrap_pi(atan2f(m->vel_ned[1], m->vel_ned[0]) - ub);
        yaw_adopt(s, a, 40.0f * DEG, m->vel_ned, pnow, m->pos_sigma_m);
        float h[NX] = {0};
        body_velocity_row(s, 1, s->v, true, h);
        fuse(s, h, 0.0f, sq(1.0f + 0.04f * speed), ALL_STATES, 0.0f);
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
            fuse(s, hv[i], zv[i], rv, ALL_STATES, 0.0f);
        }
        inject(s);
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
            reset_velocity(s, vnow, sq(steady ? 0.5f : 1.0f));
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
        reset_position(s, pnow, sq(sp) + 1.0f);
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
                fuse(s, h, pg[i] - pi[i], sq(sp) * (i == 2 ? 15.0f : 5.0f), (7u << POS), 0.0f);
            }
            inject(s);
            s->rej_p_t = 0.0f;
        } else {
            s->rej_p_t += interval;
            if (s->rej_p_t > 3.0f) {
                float pnow[3] = {0};
                for (int i = 0; i < 3; i++) {
                    pnow[i] = pg[i] + s->p[i] - pi[i];
                }
                reset_position(s, pnow, sq(sp) + 1.0f);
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
    if (vh > 20.0f && s->P[WND][WND] < sq(6.0f)) {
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

static void gnss(void *ctx, const ahrs_gnss_t *m)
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
        fault(s);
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
        motion_align(s);
        return;
    }
    if (s->phase != PH_RUN) {
        return;
    }
    cov_predict(s);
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
                    mag_forget(s);
                    s->yoff_on = false;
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
                    s->Pb[j][j] = fmaxf(s->Pb[j][j], sq(0.01f));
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

// Compare with the Earth's field at this place (tilted dipole, good to about 10 %). A field that fits in
// strength and in both its parts cannot contain a large offset. No fit proves nothing: then the
// offset has to be learned by turning.
static void mag_check_place(eskf_t *s, float F, float down, float hor)
{
    if (s->gps_age > 5.0f || s->Pb[0][0] < sq(0.04f) || tilt_var(s) > sq(3.0f * DEG)) {
        return;
    }
    const float la = (float)s->gps.lat_deg * DEG, lo = (float)s->gps.lon_deg * DEG;
    const float x = cosf(la) * cosf(lo), y = cosf(la) * sinf(lo), z = sinf(la);
    // IGRF degree 1, gauss; the field is -grad of the potential of this dipole
    const float d = -0.2935f * z - 0.0141f * x + 0.0454f * y;
    const float e_down = -2.0f * d, m2 = 0.2935f * 0.2935f + 0.0141f * 0.0141f + 0.0454f * 0.0454f;
    const float e_hor = sqrtf(fmaxf(0.0f, m2 - d * d));
    if (fabsf(F - sqrtf(e_down * e_down + e_hor * e_hor)) < 0.05f && fabsf(down - e_down) < 0.05f &&
        fabsf(hor - e_hor) < 0.05f) {
        for (int i = 0; i < 3; i++) {
            for (int j = 0; j < 3; j++) {
                s->Pb[i][j] = i == j ? fminf(s->Pb[i][i], sq(0.03f)) : 0.0f;
            }
        }
        s->hb_n = 4;
    }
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
    mag_check_place(s, F, n[2], hor);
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
    var = var / sq(hor) + sq(3.0f * DEG) + tilt_var(s) * sq(n[2] / hor);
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
            p_zero(s, DEC, 1);
            for (int j = 0; j < NX; j++) {
                s->P[DEC][j] = s->P[j][DEC] = s->P[PHI + 2][j];
            }
            s->P[DEC][DEC] = s->P[PHI + 2][PHI + 2] + var;
            s->dec = az;
            s->dec_on = true;
            float h[NX] = {0};
            h[DEC] = 1.0f; // declination is small where people fly: weak, but helps a poor start
            fuse(s, h, -s->dec, var + sq(DECLINATION_SIGMA), (1u << DEC) | (1u << (PHI + 2)), 9.0f);
            inject(s);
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
                fuse(s, h, z, var * r_corr, (1u << DEC) | (1u << (PHI + 2)), 0.0f);
                inject(s);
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
    // A much better measurement replaces the old value. Once the compass offset is known, only if the two agree
    const bool agrees = s->hb_n < 4 || z * z < 9.0f * (s->yoff_var + s->yoff_abs + var);
    if (ok && (!s->yoff_on || (var < 0.5f * s->yoff_abs && agrees))) {
        s->yoff = -az;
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
        s->ydrift = clampf(s->ydrift + gd * z, -0.3f * DEG, 0.3f * DEG);
        s->ydrift_var -= gd * s->ydrift_cov;
        s->ydrift_cov *= 1.0f - g;
        s->yoff_var *= 1.0f - g;
        s->yoff_abs = var;
        s->mag_rej_t = 0.0f;
    } else {
        s->mag_rej_t += interval;
        if (s->mag_rej_t > 30.0f) {
            s->yoff_on = false;
            mag_forget(s);
        }
    }
}

static void mag(void *ctx, const ahrs_mag_t *m)
{
    eskf_t *s = ctx;
    if (!finite3(m->field) || norm3(m->field) > 3.0f || norm3(m->field) < 0.01f) {
        return;
    }
    if (++s->unseen > 150) {
        fault(s);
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
    if (++s->mag_n >= 5 || !s->yoff_on) { // every fifth: errors are slow, work is not free
        s->mag_n = 0;
        mag_heading_step(s, a, 0.5f);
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
    if (s->phase == PH_FAULT || s->bad_t > 0.1f || s->unseen > 20 || !isfinite(tilt_var(s)) ||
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
    out->tilt_sigma_deg = sqrtf(tilt_var(s) * k * k + sq(SENSOR_AXES)) / DEG;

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
    out->heading_sigma_deg = fminf(180.0f, sqrtf(hv) / DEG);
    out->heading_valid = out->heading_sigma_deg < HEADING_VALID_DEG &&
                         (s->yaw_gps || (s->hb_n >= 4 && tilt_var(s) < sq(2.5f * DEG)));

    if (s->tilt_bad) {
        out->mode = AHRS_FAIL;
    } else if (s->aid_age < GNSS_FRESH_S) {
        out->mode = AHRS_INS;
    } else {
        out->mode = out->nav_valid ? AHRS_COAST : AHRS_DEGRADED;
    }
}

const ahrs_engine_t ahrs_engine_eskf = {
    .name = "eskf",
    .state_size = sizeof(eskf_t),
    .init = init,
    .imu = imu,
    .mag = mag,
    .gnss = gnss,
    .get = get,
};

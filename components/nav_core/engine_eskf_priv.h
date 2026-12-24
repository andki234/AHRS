// SPDX-License-Identifier: GPL-3.0-or-later
// Private to the engine_eskf*.c files: constants, state, small maths and the functions they share.
// None of the functions blocks. All work on the caller's state and use float: not for ISRs.
#pragma once

#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "ahrs_engine.h"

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
#define RULES_TILT (1.5f * DEG)      // in motion without GPS the horizon rests on rules, true on average only
#define HARD_IRON_SIGMA 0.25f        // gauss per axis, uncalibrated
#define WIND_SIGMA 8.0f              // m/s per axis
#define WIND_TAU 1800.0f             // s

// ---- Timing ----
#define COV_DIV 4                    // samples per covariance step
#define RULE_DIV (24 * COV_DIV)      // samples between uses of the motion rule
#define HIST_N 64                    // one entry per covariance step: 0.6 s, for GPS latency
#define BRIDGE_S 1.2f                // longest loss of IMU data that the filter carries over
#define COAST_S 30.5f                // 30 s, plus the time in which the next fix was due
#define GNSS_FRESH_S 1.0f

// ---- On the ground or in the air ----
// No speed decides this: one aircraft flies at 40 km/h, another still rolls at 120, and against the wind the speed over
// the ground says nothing. Only what is true of every aircraft counts, and without proof it stays FL_UNSURE.
#define CLIMB_MPS 1.5f               // up or down for CLIMB_S: no runway is so steep
#define CLIMB_S 3.0f
#define TURN_BANK 0.17f              // sine of a bank (10 deg) that the accelerometer does not feel: only a turn in the
#define TURN_S 3.0f                  // air is balanced. A low wing on the ground pulls sideways with its whole sine
#define TURN_SIDE 0.25f              // share of that sine that may be felt
#define HOVER_MPS 3.0f               // over the ground in any direction: perhaps landed, perhaps a strong headwind
#define HOVER_S 5.0f
#define LOW_WING 0.08f               // g to the side; in silence that is a low wing on the ground, not a slip

// ---- Speeds, m/s ----
#define SLOW_MPS 6.0f                // our own speed when it is known: about to stop
#define ALIGN_MPS 13.0f              // for alignment in motion and for a first azimuth from the track
#define USUAL_MPS 48.0f              // before GPS has shown the usual airspeed: the middle of 0 to 300 km/h
#define USUAL_SIGMA 20.0f            // covers the whole range
#define USUAL_TAU 300.0f             // s without GPS after which the usual airspeed is mostly forgotten

// ---- Limits for the output ----
#define TILT_FAIL_DEG 8.0f           // sigma; above this the attitude is not shown
#define TILT_OK_DEG 5.0f             // sigma to show it again
#define HEADING_VALID_DEG 15.0f
#define AIR_GUST 1.0f                // m/s that the wind of the moment differs from its average
#define AIR_VALID_MPS 2.5f           // sigma to show wind and airspeed
#define GYRO_SCALE_YAW 0.007f        // adds up in one direction through a turn: ten circles can give 25 degrees
#define MAG_ODD_S 60.0f              // a disturbance that stays so long belongs to the aircraft: learn anew
#define MAG_AGAIN_SIGMA (15.0f * DEG) // doubt about the heading after that
#define DECLINATION_SIGMA (6.0f * DEG) // unknown to this engine until GPS manoeuvres show it

typedef enum { PH_ALIGN, PH_RUN, PH_FAULT } phase_t;
typedef enum { FL_UNSURE, FL_GROUND, FL_AIR } flight_t;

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
    float run_t, rule_t;          // s since the start, and since the motion rule was last used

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
    float ym_vi[3], ym_vg[3], ym_w, ym_t, ym_A, ym_B, ym_I, ym_G, ym_S, ym_T;
    float track_t;

    flight_t flight;
    float climb, climb_t;         // GPS: vertical speed (2 s low pass), and how long it was large, s
    float turn_t, hover_t;        // s of a balanced turn, and of almost no speed over the ground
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
    float odd_t;                  // s for which the compass has changed without the gyro having seen a turn
    float field, dip_down;        // learned total field and its down part
    bool field_ok;
    float yoff, yoff_var, yoff_abs; // heading = frame azimuth + yoff while !yaw_gps
    float yaw_adj;                // rad, sum of all heading corrections that did not come from the gyro
    float ydrift, ydrift_var, ydrift_cov; // rate of yoff (gyro bias about down), variance, covariance with yoff
    bool yoff_on, dec_on;
    float mag_rej_t;

    hist_t h[HIST_N];
    uint32_t hn;
} eskf_t;

_Static_assert(sizeof(eskf_t) < 6144, "engine state is larger than planned");

static inline float sq(float x)
{
    return x * x;
}

static inline float clampf(float x, float lo, float hi)
{
    return x < lo ? lo : x > hi ? hi : x;
}

static inline float wrap_pi(float a)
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

static inline void cross(const float a[3], const float b[3], float o[3])
{
    o[0] = a[1] * b[2] - a[2] * b[1];
    o[1] = a[2] * b[0] - a[0] * b[2];
    o[2] = a[0] * b[1] - a[1] * b[0];
}

static inline float norm3(const float a[3])
{
    return sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
}

static inline bool finite3(const float a[3])
{
    return isfinite(a[0]) && isfinite(a[1]) && isfinite(a[2]);
}

static inline void q_to_c(const float q[4], float C[3][3])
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

static inline void q_mul(const float a[4], const float b[4], float o[4])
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

static inline void q_exp(const float v[3], float o[4])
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

// engine_eskf_filter.c
void eskf_set_attitude(eskf_t *s, float roll, float pitch, float yaw);
void eskf_p_zero(eskf_t *s, int i0, int n);
void eskf_p_set(eskf_t *s, int i0, int n, float var);
void eskf_cov_predict(eskf_t *s);
float eskf_fuse(eskf_t *s, const float h[NX], float z, float var, uint32_t mask, float gate);
void eskf_inject(eskf_t *s);
void eskf_rotate_frame(eskf_t *s, float a);
float eskf_tilt_var(const eskf_t *s);
void eskf_body_velocity_row(const eskf_t *s, int axis, const float u[3], bool with_wind, float h[NX]);
void eskf_fuse_motion_rule(eskf_t *s, float interval);
void eskf_fuse_vel_component(eskf_t *s, int i, float z, float var);
void eskf_reset_velocity(eskf_t *s, const float v[3], float var);
void eskf_reset_position(eskf_t *s, const float p[3], float var);
void eskf_yaw_release(eskf_t *s);

// engine_eskf_align.c
bool eskf_gps_fresh(const eskf_t *s);
float eskf_gps_speed(const eskf_t *s);
void eskf_static_align(eskf_t *s, const float g[3], const float a[3], float dt);
void eskf_rest_check(eskf_t *s, const float g[3], const float a[3], float dt);
void eskf_motion_align(eskf_t *s);
void eskf_fault(eskf_t *s);
void eskf_recover(eskf_t *s);

// engine_eskf_gnss.c
void eskf_gnss(void *ctx, const ahrs_gnss_t *m);

// engine_eskf_mag.c
void eskf_heading_predict(eskf_t *s, float dt);
void eskf_turn_doubt(eskf_t *s, float dt);
void eskf_mag(void *ctx, const ahrs_mag_t *m);

// SPDX-License-Identifier: GPL-3.0-or-later
// ArduPilot EKF3, original estimator source, behind the common engine interface.
//
// This file and shim_ap/ do what ArduPilot's drivers, AP_DAL and AP_AHRS do around the estimator: samples,
// time stamps, GPS status and arming. EKF3 delays its fusion horizon itself and getQuaternion() reads its
// output predictor, which is at the present time.
// Set up as ArduPlane with one IMU, one compass and one GPS, without airspeed and barometer (GPS height).
#include <math.h>
#include <new>
#include <stdlib.h>
#include <string.h>

#include <AP_DAL/AP_DAL.h>
#include <AP_Declination/AP_Declination.h>
#include <AP_HAL/AP_HAL.h>
#include <AP_NavEKF3/AP_NavEKF3.h>

#include "bench_env.h"

extern "C" {
#include "ahrs_engine.h"
}

namespace {

constexpr double TS = 1.0 / 417.0;
constexpr float G = 9.80665f;
enum kind_t { DEFAULT, TUNED, NOMAG };

struct app_t {
    AP_DAL dal;
    kind_t kind = DEFAULT;
    NavEKF3 *ekf = nullptr;
    double t = 0.0, t_gnss = -1e9, t_slow = 0.0;
    bool have = false, started = false, aligned = false;
    Vector3f gyro, acc; // last good sample, rad/s and m/s2
    // start-up gyro calibration
    bool calibrated = false;
    int n = 0, windows = 0;
    Vector3f sum, last, acc0, offset;
};

struct state_t {
    app_t *a; // the estimator allocates its own buffers, so it lives on the heap
};

thread_local app_t *cur; // ArduPilot has one global vehicle; the judge runs one instance per thread

void enter(app_t &a)
{
    cur = &a;
    a.dal.t_us = 1000000 + (uint64_t)llround(a.t * 1e6);
}

void init_with(void *s, kind_t kind)
{
    app_t *a = new app_t; // never freed: the interface has no close
    static_cast<state_t *>(s)->a = a;
    a->kind = kind;
    enter(*a);
    a->dal.compass().present = kind != NOMAG;
    a->ekf = new (calloc(1, sizeof(NavEKF3))) NavEKF3; // ArduPilot's objects start as zeros
}

void init_default(void *s) { init_with(s, DEFAULT); }
void init_tuned(void *s) { init_with(s, TUNED); }
void init_nomag(void *s) { init_with(s, NOMAG); }

// AP_InertialSensor calibrates the gyro at every start, before the EKF runs: means over 0.25 s are taken
// until two in a row agree within 0.1 deg/s, for at most 30 s. Without agreement the last one is used here.
void calibrate(app_t &a)
{
    if (a.n == 0) {
        a.acc0 = a.acc;
        a.sum.zero();
    }
    a.sum += a.gyro;
    if (++a.n < 104) {
        return;
    }
    const Vector3f mean = a.sum / 104.0f;
    a.n = 0;
    a.windows++;
    const bool still = (a.acc - a.acc0).length() < 0.2f;
    if ((still && a.windows > 1 && (mean - a.last).length() < radians(0.1f)) || a.windows >= 120) {
        a.offset = (mean + a.last) * 0.5f;
        a.calibrated = true;
    }
    a.last = mean;
}

void step(app_t &a)
{
    a.t += TS;
    enter(a);
    AP_DAL_InertialSensor &i = a.dal.ins();
    if (!a.calibrated) {
        calibrate(a);
        return;
    }
    i.gyro = a.gyro - a.offset;
    i.accel = a.acc;
    i.dang = i.gyro * (float)TS;
    i.dvel = a.acc * (float)TS;
    i.dt = (float)TS;
    if (a.t - a.t_gnss > 4.0) { // the GPS driver's time-out
        a.dal.gps().st = AP_DAL_GPS::NO_GPS;
    }
    if (!a.started) {
        a.started = a.ekf->InitialiseFilter();
    } else {
        a.ekf->UpdateFilter();
        nav_filter_status st;
        a.ekf->getFilterStatus(st);
        a.aligned |= st.flags.attitude;
    }
}

void imu(void *s, const ahrs_imu_t *m)
{
    app_t &a = *static_cast<state_t *>(s)->a;
    const Vector3f g(m->gyro[0], m->gyro[1], m->gyro[2]), f(m->acc[0], m->acc[1], m->acc[2]);
    if (!g.is_nan() && !g.is_inf() && !f.is_nan() && !f.is_inf()) {
        a.gyro = g;
        a.acc = f * G;
        a.have = true;
    }
    int n = isfinite(m->dt) ? (int)lround((double)m->dt / TS) : 1;
    n = n < 1 ? 1 : n > 1000 ? 1000 : n;
    while (n--) {
        if (a.have) {
            step(a); // missing or invalid samples are filled with the last good one
        } else {
            a.t += TS;
        }
    }
}

void mag(void *s, const ahrs_mag_t *m)
{
    app_t &a = *static_cast<state_t *>(s)->a;
    enter(a);
    const Vector3f b(m->field[0], m->field[1], m->field[2]);
    if (!b.is_nan() && !b.is_inf()) {
        a.dal.compass().field = b * 1000.0f; // milligauss
        a.dal.compass().t_us = a.dal.micros();
    }
}

void gnss(void *s, const ahrs_gnss_t *m)
{
    app_t &a = *static_cast<state_t *>(s)->a;
    enter(a);
    AP_DAL_GPS &g = a.dal.gps();
    a.t_gnss = a.t;
    const Vector3f v(m->vel_ned[0], m->vel_ned[1], m->vel_ned[2]);
    const bool ok = m->valid && isfinite(m->lat_deg) && isfinite(m->lon_deg) && isfinite(m->alt_m) &&
                    !v.is_nan() && !v.is_inf();
    g.st = ok ? AP_DAL_GPS::GPS_OK_FIX_3D : AP_DAL_GPS::NO_FIX;
    g.t_ms = a.dal.millis();
    if (!ok) {
        return;
    }
    g.loc = Location((int32_t)llround(m->lat_deg * 1e7), (int32_t)llround(m->lon_deg * 1e7),
                     (int32_t)lround((double)m->alt_m * 100.0), Location::AltFrame::ABSOLUTE);
    g.vel = v;
    g.hacc = m->pos_sigma_m;
    g.vacc = 1.5f * m->pos_sigma_m; // the interface has no vertical number; usual ratio for GPS
    g.sacc = m->vel_sigma_mps;
    g.lag = m->age_s;
    // The pilot arms before the take-off roll and disarms after landing. The interface has no such switch,
    // so motion on the ground stands in for it.
    const float speed = v.length();
    if (speed > 2.0f) {
        a.dal.armed = true;
        a.t_slow = a.t;
    } else if (a.t - a.t_slow > 10.0) {
        a.dal.armed = false;
    }
}

void get(const void *s, ahrs_output_t *o)
{
    app_t &a = *static_cast<const state_t *>(s)->a;
    memset(o, 0, sizeof(*o));
    o->q[0] = 1.0f;
    o->tilt_sigma_deg = o->heading_sigma_deg = o->pos_sigma_m = -1.0f; // EKF3 has no public accuracy output
    // Without a barometer nothing holds the attitude until the GPS checks have passed (10 s), although
    // healthy() is already true, so wait for EKF3's own report that tilt and yaw are aligned.
    if (!a.aligned) {
        return;
    }
    enter(a);
    if (!a.ekf->healthy()) { // what AP_AHRS looks at
        o->mode = AHRS_FAIL;
        return;
    }
    nav_filter_status st;
    a.ekf->getFilterStatus(st);
    Quaternion q;
    Vector3f v, b;
    Location p;
    a.ekf->getQuaternion(q);
    a.ekf->getVelNED(v);
    a.ekf->getGyroBias(-1, b);
    const bool have_pos = a.ekf->getLLH(p);
    Vector2p ne;
    Location origin;
    if (!have_pos && a.ekf->getPosNE(ne) && a.ekf->getOriginLLH(origin)) {
        // getLLH() freezes when the GPS height is gone; the dead-reckoned position is still available
        p.lat = origin.lat;
        p.lng = origin.lng;
        p.offset(ne.x, ne.y);
    }
    o->nav_valid = have_pos && (st.flags.horiz_pos_abs || st.flags.horiz_pos_rel);
    o->mode = st.flags.using_gps ? AHRS_INS : o->nav_valid ? AHRS_COAST : AHRS_DEGRADED;
    for (int i = 0; i < 4; i++) {
        o->q[i] = q[i];
    }
    for (int i = 0; i < 3; i++) {
        o->vel_ned[i] = v[i];
        o->gyro_bias[i] = a.offset[i] - b[i]; // EKF3 returns the correction to add
    }
    o->heading_valid = st.flags.attitude; // includes the yaw alignment
    o->lat_deg = p.lat * 1e-7;
    o->lon_deg = p.lng * 1e-7;
    o->alt_m = (float)(p.alt * 0.01);
}

} // namespace

AP_DAL &AP::dal() { return cur->dal; }
uint64_t bench_ekf3_micros() { return cur->dal.t_us; }

// ArduPlane's own defaults, except what this installation needs and what was tuned on development seeds
float bench_ekf3_param(const char *name, float def)
{
    if (!strcmp(name, "1_POSZ")) {
        return (float)(int)AP_NavEKF_Source::SourceZ::GPS; // no barometer
    }
    if (cur->kind == NOMAG && !strcmp(name, "1_YAW")) {
        return (float)(int)AP_NavEKF_Source::SourceYaw::GSF;
    }
    if (cur->kind == DEFAULT) {
        return def;
    }
    if (!strcmp(name, "ACC_BIAS_LIM")) {
        def = 0.5f;
    }
    if (cur->kind == NOMAG && !strcmp(name, "GBIAS_P_NSE")) {
        def = 3.0e-4f;
    }
    char env[40];
    snprintf(env, sizeof(env), "E_%s", name);
    return (float)tune(env, (double)def);
}

// The field of the simulator instead of ArduPilot's world table, as for the other engines
bool AP_Declination::get_mag_field_ef(float, float, float &intensity_gauss,
                                       float &declination_deg, float &inclination_deg)
{
    intensity_gauss = 0.50596f;
    declination_deg = 0.0f;
    inclination_deg = 71.565f;
    return true;
}
float AP_Declination::get_declination(float, float) { return 0.0f; }
Vector3f AP_Declination::get_earth_field_ga(const Location &) { return Vector3f(0.16f, 0.0f, 0.48f); }

static AP_HAL::Util util;
static const AP_HAL::HAL hal_bench{&util};
extern const AP_HAL::HAL &hal;
const AP_HAL::HAL &hal = hal_bench;

extern "C" const ahrs_engine_t ahrs_engine_ekf3 = {"ekf3", sizeof(state_t), init_tuned, imu, mag, gnss, get};
extern "C" const ahrs_engine_t ahrs_engine_ekf3_def = {"ekf3_def", sizeof(state_t), init_default, imu, mag, gnss, get};
extern "C" const ahrs_engine_t ahrs_engine_ekf3_nomag =
    {"ekf3_nomag", sizeof(state_t), init_nomag, imu, mag, gnss, get};

// Telemetry, left out of the build
#include <AP_NavEKF3/AP_NavEKF3_core.h>
void NavEKF3_core::send_status_report(GCS_MAVLINK &) const {}

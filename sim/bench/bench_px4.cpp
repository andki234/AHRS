// SPDX-License-Identifier: GPL-3.0-or-later
// PX4 EKF2, original estimator source, behind the common engine interface.
//
// This file does what EKF2.cpp, VehicleIMU and FixedwingLandDetector do around the estimator in PX4:
// delta angles and velocities, time stamps, landed and at-rest flags, and it reads the output predictor,
// which carries the delayed filter state forward to the present.
// Set up as a fixed wing with GPS and compass, without airspeed and barometer (GPS height is the reference).
#include <math.h>
#include <string.h>

#include "EKF/ekf.h"
#include "bench_env.h"

extern "C" {
#include "ahrs_engine.h"
}

namespace {

constexpr float DEG_F = 3.14159265f / 180.0f;
constexpr double TS = 1.0 / 417.0;
constexpr float G = 9.80665f;

struct app_t {
    Ekf ekf;
    double t = 0.0;                        // s
    uint64_t now_us() const { return 1000000 + (uint64_t)llround(t * 1e6); }
    matrix::Vector3f gyro, acc;            // last good sample, rad/s and m/s2
    bool have = false, tuned = false, compass = true;
    // land detector
    int n = 0;
    float vib_g = 0.0f, vib_a = 0.0f;      // as in VehicleIMU
    float v_xy = 0.0f, v_z = 0.0f, a_xy = 0.0f, rot = 0.0f;
    double t_moved = 0.0, t_flying = -1.0; // last time the test failed
    bool landed = true;
    // start-up gyro calibration
    bool calibrated = false;
    int n_cal = 0, windows = 0;
    matrix::Vector3f sum, last, acc0, offset;
};

struct state_t {
    app_t *a; // the estimator allocates its own buffers, so it lives on the heap
};

void configure(app_t &a)
{
    Ekf &e = a.ekf;
    parameters &p = *e.getParamHandle();
    const bool t = a.tuned;
    // Defaults of EKF2's parameter files where they differ from those in the source
    p.ekf2_imu_ctrl = 7;
    p.ekf2_gps_ctrl = 7;
    p.ekf2_gps_v_noise = 0.3f;
    p.ekf2_gps_check = 2047;
    p.ekf2_mag_check = 1;
    p.ekf2_acc_b_noise = 3.0e-3f;
    p.ekf2_wind_nsd = 0.05f;
    p.ekf2_gyr_b_lim = 0.15f;
    // rc.fw_defaults
    p.ekf2_arsp_thr = 8.0f;
    p.ekf2_fuse_beta = 1;
    p.ekf2_mag_acclim = 0.0f;
    p.ekf2_req_eph = 10.0f;
    p.ekf2_req_epv = 10.0f;
    p.ekf2_req_hdrift = 0.5f;
    p.ekf2_req_pdop = 4.0f;
    p.ekf2_req_sacc = 1.0f;
    p.ekf2_req_vdrift = 1.0f;
    // This installation: GPS height, GPS up to 0.15 s late, speeds up to 65 m/s plus wind
    p.ekf2_hgt_ref = static_cast<int32_t>(HeightSensor::GNSS);
    p.ekf2_delay_max = 170.0f;
    p.ekf2_gsf_tas = 50.0f;
    // px4: tuned on development seeds with a calibrated compass, which PX4 requires.
    // px4_nomag: EKF2_MAG_TYPE none, heading from GPS and acceleration only; other values gave no improvement.
    if (t) {
        p.ekf2_gyr_noise = (float)tune("P_GYR", a.compass ? 0.008 : p.ekf2_gyr_noise);
        p.ekf2_acc_noise = (float)tune("P_ACC", a.compass ? 0.2 : p.ekf2_acc_noise);
        p.ekf2_gyr_b_noise = (float)tune("P_GYRB", p.ekf2_gyr_b_noise);
        p.ekf2_acc_b_noise = (float)tune("P_ACCB", p.ekf2_acc_b_noise);
        p.ekf2_gbias_init = (float)tune("P_GBI", a.compass ? 0.02 : p.ekf2_gbias_init);
        p.ekf2_abias_init = (float)tune("P_ABI", p.ekf2_abias_init);
        p.ekf2_gps_v_noise = (float)tune("P_VN", p.ekf2_gps_v_noise);
        p.ekf2_gps_p_noise = (float)tune("P_PN", p.ekf2_gps_p_noise);
        p.ekf2_beta_noise = (float)tune("P_BETA", p.ekf2_beta_noise);
        p.ekf2_grav_noise = (float)tune("P_GRAV", a.compass ? 2.5 : p.ekf2_grav_noise);
        p.ekf2_mag_noise = (float)tune("P_MAGN", p.ekf2_mag_noise);
        p.ekf2_mag_type = (int32_t)tune("P_MAGT", a.compass ? p.ekf2_mag_type : 5);
        p.ekf2_mag_check = (int32_t)tune("P_MAGC", p.ekf2_mag_check);
        p.ekf2_wind_nsd = (float)tune("P_WIND", p.ekf2_wind_nsd);
        p.ekf2_noaid_tout = (int32_t)tune("P_TOUT", p.ekf2_noaid_tout);
    }
    FusionControl &f = *e.getFusionControlHandle();
    f.gps.enabled = f.mag.enabled = true;
    e.set_min_required_gps_health_time(10000000);
    e.output_predictor().set_pos_correction_tc(0.25f);
    e.output_predictor().set_vel_correction_tc(0.25f);
    e.updateParameters();
}

// FixedwingLandDetector::_get_landed_state() with its default parameters and no airspeed, always armed,
// and LandDetector::UpdateVehicleAtRest()
void land_detector(app_t &a)
{
    const float dt = 8.0f * (float)TS;
    const matrix::Vector3f w = a.gyro - a.offset - a.ekf.getGyroBias(), v = a.ekf.getVelocity();
    const bool v_ok = a.ekf.isLocalHorizontalPositionValid();
    if (v_ok) {
        a.v_xy = 0.97f * a.v_xy + 0.03f * v.xy().norm();
    }
    a.v_z = 0.99f * a.v_z + 0.01f * fabsf(v(2));
    a.a_xy = 0.8f * a.a_xy + 0.18f * a.acc.xy().norm();
    a.rot = 0.95f * a.rot + 0.05f * w.norm();
    const bool low = a.v_xy < 0.7f * 5.0f && a.v_z < 1.0f && a.a_xy < 8.0f && (v_ok || a.rot < 0.5f * DEG_F);
    if (!low) {
        a.t_flying = a.t;
        a.landed = false;
    } else if (a.t - a.t_flying > 2.0) {
        a.landed = true;
    }
    // PX4 looks at vibration and rate only. The simulated ground is perfectly smooth, so slow taxiing would
    // pass as standing still; real taxiing would not. The speed is therefore looked at too, when it is known.
    if (w.norm() > 3.0f * DEG_F || a.vib_g > 0.02f || a.vib_a > 1.2f || (v_ok && v.xy().norm() > 1.0f)) {
        a.t_moved = a.t;
    }
    systemFlagUpdate f{};
    f.time_us = a.now_us();
    f.at_rest = a.landed && a.t - a.t_moved > 1.0;
    f.in_air = !a.landed;
    f.is_fixed_wing = true;
    a.ekf.setSystemFlagData(f);
}

void init_with(void *s, bool tuned, bool compass)
{
    state_t *e = static_cast<state_t *>(s);
    e->a = new app_t; // never freed: the interface has no close
    e->a->tuned = tuned;
    e->a->compass = compass;
    configure(*e->a);
}

void init_default(void *s) { init_with(s, false, true); }
void init_tuned(void *s) { init_with(s, true, true); }
void init_nomag(void *s) { init_with(s, true, false); }

// PX4's gyro_calibration module measures the gyro offset at rest while disarmed. Here: means over 0.25 s, until
// two in a row agree within 0.1 deg/s with a steady accelerometer. After 2 s without rest the EKF starts without.
void calibrate(app_t &a)
{
    if (a.n_cal == 0) {
        a.acc0 = a.acc;
        a.sum.zero();
    }
    a.sum += a.gyro;
    if (++a.n_cal < 104) {
        return;
    }
    const matrix::Vector3f mean = a.sum / 104.0f;
    a.n_cal = 0;
    a.windows++;
    if ((a.acc - a.acc0).norm() < 0.2f && a.windows > 1 && (mean - a.last).norm() < 0.1f * DEG_F) {
        a.offset = (mean + a.last) * 0.5f;
        a.calibrated = true;
    } else if (a.windows >= 8) {
        a.calibrated = true;
    }
    a.last = mean;
}

void step(app_t &a)
{
    a.t += TS;
    if (!a.calibrated && tune("P_CAL", 1) != 0.0) {
        calibrate(a);
        return;
    }
    imuSample m{};
    m.time_us = a.now_us();
    m.delta_ang = (a.gyro - a.offset) * (float)TS;
    m.delta_vel = a.acc * (float)TS;
    m.delta_ang_dt = m.delta_vel_dt = (float)TS;
    for (int i = 0; i < 3; i++) {
        m.delta_vel_clipping[i] = fabsf(a.acc(i)) > 7.9f * G;
    }
    a.ekf.setIMUData(m);
    if (++a.n % 8 == 0) {
        land_detector(a);
    }
    a.ekf.update();
}

void imu(void *s, const ahrs_imu_t *m)
{
    app_t &a = *static_cast<state_t *>(s)->a;
    const matrix::Vector3f g(m->gyro), f(m->acc);
    if (g.isAllFinite() && f.isAllFinite()) {
        if (a.have) {
            a.vib_g = 0.99f * a.vib_g + 0.01f * (g - a.gyro).norm();
            a.vib_a = 0.99f * a.vib_a + 0.01f * (f * G - a.acc).norm();
        }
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
    const matrix::Vector3f b(m->field);
    if (b.isAllFinite()) {
        a.ekf.setMagData(magSample{a.now_us(), b, false});
    }
}

void gnss(void *s, const ahrs_gnss_t *m)
{
    app_t &a = *static_cast<state_t *>(s)->a;
    gnssSample g{};
    g.time_us = a.now_us() - (uint64_t)((double)m->age_s * 1e6);
    g.lat = m->lat_deg;
    g.lon = m->lon_deg;
    g.alt = m->alt_m;
    g.vel = matrix::Vector3f(m->vel_ned);
    g.hacc = m->pos_sigma_m;
    g.vacc = 1.5f * m->pos_sigma_m; // the interface has no vertical number; usual ratio for GPS
    g.sacc = m->vel_sigma_mps;
    g.fix_type = m->valid ? 3 : 0;
    g.nsats = m->valid ? 12 : 0;
    g.pdop = 1.5f;
    g.yaw = NAN;
    if (isfinite(g.lat) && isfinite(g.lon) && isfinite(g.alt) && g.vel.isAllFinite()) { // the driver's job
        a.ekf.setGpsData(g);
    }
}

void get(const void *s, ahrs_output_t *o)
{
    app_t &a = *static_cast<const state_t *>(s)->a;
    const Ekf &e = a.ekf;
    memset(o, 0, sizeof(*o));
    o->q[0] = 1.0f;
    if (!e.attitude_valid()) {
        return; // AHRS_ALIGN; PX4 publishes no attitude before this
    }
    const auto &c = e.control_status_flags();
    const matrix::Quatf q = e.getQuaternion();
    const LatLonAlt p = e.getLatLonAlt();
    const matrix::Vector3f v = e.getVelocity(), b = e.getGyroBias() + a.offset;
    o->nav_valid = e.isGlobalHorizontalPositionValid();
    o->mode = c.gnss_pos || c.gnss_vel ? (c.inertial_dead_reckoning ? AHRS_COAST : AHRS_INS)
                                       : o->nav_valid ? AHRS_COAST : AHRS_DEGRADED;
    q.copyTo(o->q);
    v.copyTo(o->vel_ned);
    b.copyTo(o->gyro_bias);
    o->tilt_sigma_deg = sqrtf(e.getTiltVariance()) / DEG_F;
    o->heading_valid = e.isYawFinalAlignComplete();
    o->heading_sigma_deg = sqrtf(e.getYawVar()) / DEG_F;
    o->lat_deg = p.latitude_deg();
    o->lon_deg = p.longitude_deg();
    o->alt_m = p.altitude();
    float epv;
    e.get_ekf_gpos_accuracy(&o->pos_sigma_m, &epv);
}

} // namespace

extern "C" const ahrs_engine_t ahrs_engine_px4 = {"px4", sizeof(state_t), init_tuned, imu, mag, gnss, get};
extern "C" const ahrs_engine_t ahrs_engine_px4_def = {"px4_def", sizeof(state_t), init_default, imu, mag, gnss, get};
extern "C" const ahrs_engine_t ahrs_engine_px4_nomag = {"px4_nomag", sizeof(state_t), init_nomag, imu, mag, gnss, get};

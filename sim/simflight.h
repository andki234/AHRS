// SPDX-License-Identifier: GPL-3.0-or-later
// Flight and sensor simulator. Truth in double precision; sensors as the engines would see them.
// Body axes: X forward, Y right, Z down. Navigation axes: north, east, down.
#pragma once

#include "ahrs_engine.h"

#ifdef __cplusplus
extern "C" {
#endif

#define SIM_RATE_HZ 417.0
#define SIM_G 9.80665 // m/s2, the same everywhere
#define SIM_PI 3.14159265358979323846
#define SIM_DEG (SIM_PI / 180.0)
#define SIM_MAX_DROPS 6
#define SIM_MAX_PHASES 16

typedef struct {
    double r[3][3];       // body to NED
    double roll, pitch, yaw; // rad
    double vel[3];        // m/s, NED
    double lat, lon, alt; // rad, rad, m
    double w[3];          // rad/s, mean over the sample interval
    double f[3];          // specific force in g, mean over the sample interval
    double airspeed;      // m/s
    double wind[2];       // m/s, north and east, without gusts
    double windy;         // share of it that acts: 0 on the ground, where the simulator has none, 1 in the air
} sim_truth_t;

typedef struct {
    double t; // s since power-up
    sim_truth_t truth;
    bool has_imu, has_mag, has_gnss; // which of the measurements below are new
    ahrs_imu_t imu;
    ahrs_mag_t mag;
    ahrs_gnss_t gnss;
} sim_sample_t;

typedef struct {
    double t0, t1;
} sim_span_t;

typedef struct {
    const char *name;
    double t0; // it lasts until the next one
} sim_phase_t;

typedef struct {
    double t_eval; // errors count from here
    double t_end;
    bool acc_calibrated, mag_calibrated;
    int n_drops;
    sim_span_t drop[SIM_MAX_DROPS]; // deliberate GPS dropouts
    int n_phases;
    sim_phase_t phase[SIM_MAX_PHASES]; // parts of the flight, in the low_ scenarios only
} sim_info_t;

typedef struct sim sim_t;

int sim_scenario_count(void);
const char *sim_scenario_name(int scenario);
const char *sim_scenario_text(int scenario);
bool sim_scenario_uses_gps(int scenario, bool gps); // some make no sense with, or without, GPS

sim_t *sim_open(int scenario, unsigned seed, bool gps);
const sim_info_t *sim_info(const sim_t *s);
bool sim_step(sim_t *s, sim_sample_t *out); // false at the end
void sim_close(sim_t *s);

#ifdef __cplusplus
}
#endif

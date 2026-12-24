// SPDX-License-Identifier: GPL-3.0-or-later
// Common interface for attitude/navigation engines, so they can be compared on identical data.
// Plain C, float in the fast path, no heap, no ESP-IDF includes. Must build with xtensa GCC and clang.
// No function here blocks or keeps state of its own: any task may use its own engine. Float, so not for ISRs.
// Body axes: X forward, Y right, Z down. Navigation axes: north, east, down.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    float dt;      // s since the previous sample, nominally 1/417
    float gyro[3]; // rad/s
    float acc[3];  // specific force in g; level and at rest: 0, 0, -1
    float temp_c;
    bool acc_calibrated; // offsets removed to a few mg; allows stricter checks
} ahrs_imu_t;

typedef struct {
    float field[3]; // gauss, body axes
} ahrs_mag_t;

typedef struct {
    bool valid;           // 3D fix
    double lat_deg, lon_deg;
    float alt_m;
    float vel_ned[3];     // m/s
    float pos_sigma_m;    // receiver's own horizontal estimate
    float vel_sigma_mps;
    float age_s;          // how old the measurement is when delivered
} ahrs_gnss_t;

typedef enum {
    AHRS_ALIGN = 0,    // no attitude yet
    AHRS_DEGRADED = 1, // attitude valid, no GPS aiding
    AHRS_FAIL = 2,     // attitude must not be shown
    AHRS_INS = 3,      // GPS aided
    AHRS_COAST = 4,    // GPS lost, position still usable
} ahrs_mode_t;

typedef struct {
    ahrs_mode_t mode;
    float q[4];              // body to NED
    float tilt_sigma_deg;    // honest 1-sigma of the worst of roll and pitch
    bool heading_valid;      // heading is referenced to north, not only relative
    float heading_sigma_deg;
    float yaw_adjust;        // rad: how much compass and GPS have turned the heading. Yaw in q minus this is the
                             // gyro alone, which never jumps. 0 from engines that do not report it
    float gyro_bias[3];      // rad/s
    bool nav_valid;          // position and velocity usable
    double lat_deg, lon_deg;
    float alt_m;
    float vel_ned[3];
    float pos_sigma_m;
    bool air_valid;          // wind and airspeed usable. They are worked out from GPS and heading, not measured: too
                             // slow and too coarse to tell how close the aircraft is to a stall
    float wind_ned[2];       // m/s, where the air moves to; the average of many minutes
    float airspeed_mps;      // true airspeed: speed over the ground without that wind
    float air_sigma_mps;     // of both, in the worst direction
} ahrs_output_t;

typedef struct {
    const char *name;
    size_t state_size; // the caller supplies the memory, 8-byte aligned
    void (*init)(void *s);
    void (*imu)(void *s, const ahrs_imu_t *m);
    void (*mag)(void *s, const ahrs_mag_t *m);   // about 80 Hz
    void (*gnss)(void *s, const ahrs_gnss_t *m); // about 5 Hz
    void (*get)(const void *s, ahrs_output_t *out);
} ahrs_engine_t;

extern const ahrs_engine_t ahrs_engine_baseline; // engine_baseline.c: the simple filter in att.c

#ifdef __cplusplus
}
#endif

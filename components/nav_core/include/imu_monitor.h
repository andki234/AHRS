// SPDX-License-Identifier: GPL-3.0-or-later
// Watches the raw sensor data: stuck, overloaded, missing or shaking. One monitor for each sensor.
// Plain C, no ESP-IDF includes. No function blocks. They use float: not for ISRs.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int16_t prev[6];         // gyro and accelerometer, counts
    int same[6];             // equal values in a row
    float acc_slow[3];       // g
    float vib_var;           // g^2, what is left above the slow part
    float owed_s;            // time that passed without samples and that the engine does not know of yet
} imu_monitor_t; // all zero is a new monitor

/** The sensor has been restarted: forget how long its values have been equal. */
void imu_monitor_restart(imu_monitor_t *m);

/** Call for every sample. True when an axis repeats one value: it has stopped measuring, and only a restart cures it. */
bool imu_monitor_stuck(imu_monitor_t *m, const int16_t raw[6]);

/** True when an axis is at the end of what the engine accepts. raw is at +-500 deg/s and +-16 g. */
bool imu_monitor_saturated(const int16_t raw[6]);

/** Call for every sample. gyro in rad/s, acc in g, dt in s. True when the board turns or shakes. */
bool imu_monitor_moving(imu_monitor_t *m, const float gyro[3], const float acc[3], float dt);

/** RMS per axis above some Hz, g. */
float imu_monitor_vibration(const imu_monitor_t *m);

/** Call for every poll with the time since the last poll and the number of samples that came. Returns the time in s
 * that passed and that no sample covers, once: the engine must know, or a turn goes unseen. more: samples may wait. */
float imu_monitor_missing(imu_monitor_t *m, float elapsed_s, int samples, float rate_hz, bool more);

#ifdef __cplusplus
}
#endif

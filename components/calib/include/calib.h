// SPDX-License-Identifier: GPL-3.0-or-later
// Accelerometer and compass calibration, in sensor axes. display/calibrate.py calculates it.
#pragma once

#include <stdbool.h>
#include <stdint.h>

// Sent over USB and stored in flash as it is: change LINK_VERSION and CALIB_KEY with it
typedef struct __attribute__((packed)) {
    uint8_t acc_ok, mag_ok; // 0: not calibrated, that part is left alone
    float acc_offset[3];    // g
    float acc_scale[3];
    float mag_offset[3]; // gauss
    float mag_matrix[9]; // row by row
} calib_t;

/** Reject values that no working sensor could need. */
bool calib_valid(const calib_t *c);

/** corrected = (raw - offset) * scale */
void calib_acc(const calib_t *c, float a[3]);

/** corrected = matrix * (raw - offset) */
void calib_mag(const calib_t *c, float m[3]);

/** Load from flash; leaves "not calibrated" when nothing valid is stored. */
void calib_load(calib_t *c);

/** Store in flash. Returns false if it could not be saved. */
bool calib_save(const calib_t *c);

// SPDX-License-Identifier: GPL-3.0-or-later
// LSM6DSOX gyro and accelerometer over I2C, read through its FIFO.
// Every function waits for the bus, at most 20 ms per transfer. Only one task may use a sensor. Not for ISRs.
#pragma once

#include <stdint.h>

#include "driver/i2c_master.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

#define IMU_GYRO_DPS_PER_LSB 0.0175f // +-500 dps
#define IMU_ACC_G_PER_LSB 0.000488f  // +-16 g: a bump in rough air on top of vibration must not clip
#define IMU_BATCH_MAX 32             // FIFO words for each read; a sample is two words

typedef struct {
    int16_t raw[6]; // counts: gyro X, Y, Z, then accelerometer X, Y, Z, in sensor axes
} imu_sample_t;

typedef struct {
    i2c_master_dev_handle_t dev;
    uint8_t who_am_i;
    float rate_hz; // true sample rate from the factory trim
    uint32_t overruns, pair_errors;
    imu_sample_t part;
    uint8_t have; // bit 0 gyro, bit 1 accel
    uint8_t slot; // time slot of the waiting half
} imu_t; // private to the driver, except who_am_i, rate_hz and the counters

/** Add the sensor to the bus. Does not talk to it. */
esp_err_t imu_attach(imu_t *imu, i2c_master_bus_handle_t bus, uint8_t addr);

/** Reset and configure the sensor and start its FIFO. Also waits 10 ms for the reset. Logs what went wrong. */
esp_err_t imu_start(imu_t *imu);

/** Read at most IMU_BATCH_MAX words, so about half as many samples, into out[IMU_BATCH_MAX]. Called at the loop rate, so it does not log. */
esp_err_t imu_read(imu_t *imu, imu_sample_t *out, int *count);

/** Sensor temperature. Leaves celsius unchanged on an error; does not log. */
esp_err_t imu_temperature(imu_t *imu, float *celsius);

#ifdef __cplusplus
}
#endif

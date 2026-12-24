// SPDX-License-Identifier: GPL-3.0-or-later
// LSM6DSOX gyro and accelerometer over I2C, read through its FIFO.
#pragma once

#include "driver/i2c_master.h"
#include "esp_err.h"
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define IMU_GYRO_DPS_PER_LSB 0.0175f // +-500 dps
#define IMU_ACC_G_PER_LSB 0.000488f  // +-16 g: a bump in rough air on top of vibration must not clip
#define IMU_BATCH_MAX 32

typedef struct {
    int16_t gyro[3], acc[3];
} imu_sample_t;

typedef struct {
    i2c_master_dev_handle_t dev;
    uint8_t who_am_i;
    float rate_hz; // true sample rate from the factory trim
    uint32_t overruns, pair_errors;
    imu_sample_t part;
    uint8_t have; // bit 0 gyro, bit 1 accel
} imu_t;

/** Add the sensor to the bus. Does not talk to it. */
esp_err_t imu_attach(imu_t *imu, i2c_master_bus_handle_t bus, uint8_t addr);

/** Reset and configure the sensor and start its FIFO. */
esp_err_t imu_start(imu_t *imu);

/** Read all waiting samples (at most IMU_BATCH_MAX) into out. */
esp_err_t imu_read(imu_t *imu, imu_sample_t *out, int *count);

esp_err_t imu_temperature(imu_t *imu, float *celsius);

#ifdef __cplusplus
}
#endif

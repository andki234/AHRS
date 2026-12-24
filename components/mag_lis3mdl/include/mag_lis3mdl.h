// SPDX-License-Identifier: GPL-3.0-or-later
// LIS3MDL magnetometer over I2C.
#pragma once

#include "driver/i2c_master.h"
#include "esp_err.h"
#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define MAG_GAUSS_PER_LSB (1.0f / 6842.0f) // +-4 gauss

/** Check, configure and start the sensor: 80 Hz, ultra-high performance. */
esp_err_t mag_start(i2c_master_dev_handle_t dev);

/** Read one sample in sensor axes. fresh is false when there is nothing new. */
esp_err_t mag_read(i2c_master_dev_handle_t dev, int16_t out[3], bool *fresh);

#ifdef __cplusplus
}
#endif

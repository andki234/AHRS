// SPDX-License-Identifier: GPL-3.0-or-later
// The sensor loop: reads the sensors, runs the attitude engine and reports to the PC over USB.
#pragma once

#include "driver/i2c_master.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Load the calibration, add the sensors to the bus and start the loop. Call once, after the USB driver is
 * installed. Reads flash, so it blocks for some ms; not for ISRs. A missing sensor is no error here: the loop
 * looks for it and reports FAIL until it answers. */
esp_err_t ahrs_task_start(i2c_master_bus_handle_t bus);

#ifdef __cplusplus
}
#endif

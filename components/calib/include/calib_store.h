// SPDX-License-Identifier: GPL-3.0-or-later
// Keeps the calibration in the board's flash. Separate from calib.h, which is plain C.
#pragma once

#include "calib.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Load from flash. On an error, also when nothing is stored yet, c is left as "not calibrated". */
esp_err_t calib_load(calib_t *c);

/** Store in flash. */
esp_err_t calib_save(const calib_t *c);

#ifdef __cplusplus
}
#endif

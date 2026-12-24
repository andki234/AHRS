// SPDX-License-Identifier: GPL-3.0-or-later
// Keeps the calibration in the board's flash. Separate from calib.h, which is plain C.
#pragma once

#include "esp_err.h"

#include "calib.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Load from flash. On an error, also when nothing is stored yet, c is left as "not calibrated".
 * Blocks for some ms. Not for ISRs. */
esp_err_t calib_load(calib_t *c);

/** Store in flash. Blocks for some ms and stops other code on both cores meanwhile: never while the attitude
 * is in use. Call calib_load() first. Not for ISRs. */
esp_err_t calib_save(const calib_t *c);

#ifdef __cplusplus
}
#endif

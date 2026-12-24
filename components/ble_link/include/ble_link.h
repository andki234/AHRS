// SPDX-License-Identifier: GPL-3.0-or-later
// The packets of the link component over Bluetooth LE, to one phone at a time.
// Only outwards: nothing that a phone sends can change the board, so no pairing is needed. Anybody near can listen.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/** Start Bluetooth and become visible as "AHRS". Call once, before the sensor loop. Blocks some 100 ms while the
 * radio is calibrated; not for ISRs. Without Bluetooth, ble_link_send() does nothing. */
esp_err_t ble_link_start(void);

/** Send one complete frame if a phone listens. False if there was no room, and then nothing is sent.
 * Does not block. Only one task may call it; not for ISRs. */
bool ble_link_send(const uint8_t *frame, size_t len);

#ifdef __cplusplus
}
#endif

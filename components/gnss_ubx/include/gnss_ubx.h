// SPDX-License-Identifier: GPL-3.0-or-later
// u-blox receiver (NEO-M9N) on UART1, with its time pulse. Other receivers that send UBX-NAV-PVT and take
// UBX-CFG-VALSET should work too. Its stored settings are never changed.
#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#include "ahrs_engine.h"
#include "ubx.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    int tx; // to the receiver
    int rx; // from the receiver
    int pps;
} gnss_pins_t;

typedef struct {
    ubx_pvt_t pvt;
    ahrs_gnss_t m; // the same for the engine, with its age
    bool pps;      // the age is measured, not assumed
} gnss_fix_t;

/** Install the drivers. The receiver does not have to answer yet. Call once, at start-up, from the core that
 * is to take the interrupts. Installs the GPIO interrupt service. Does not wait. */
esp_err_t gnss_start(const gnss_pins_t *pins);

/** Read what has arrived, and set up the receiver when it does not send. True when there is a new message in
 * out; look at out->m.valid. Never waits. Only one task may call it. */
bool gnss_poll(gnss_fix_t *out);

/** The receiver has sent something usable lately. Same task as gnss_poll(). */
bool gnss_answers(void);

#ifdef __cplusplus
}
#endif

// SPDX-License-Identifier: GPL-3.0-or-later
// Private to ahrs_task: packets to the PC over the USB driver that main has installed, and to a phone
// over Bluetooth. Commands come over USB only.
// Nothing here waits: with nobody listening the sensor loop must still run. Only the sensor task may call it.
#pragma once

#include <stddef.h>
#include <stdint.h>

#include "ahrs_engine.h"
#include "ahrs_view.h"
#include "gnss_ubx.h"
#include "imu_lsm6dsox.h"
#include "link.h"

/** Send one packet, or count it as dropped when there is no room. */
void telemetry_send(link_type_t type, const void *payload, size_t len);

/** Send attitude, its uncertainty and its status as one packet. Values are left out unless the mode is valid. */
void telemetry_att(const ahrs_output_t *o, const ahrs_view_t *v);

/** Send position and velocity of the filter. Values are left out unless they are valid. */
void telemetry_nav(const ahrs_output_t *o);

/** Send what the receiver says. NULL: it does not answer. */
void telemetry_gnss(const gnss_fix_t *f);

/** Send n raw samples. first is the running number of the first one. */
void telemetry_raw(const imu_sample_t *s, int n, uint32_t first);

/** Read received bytes. Returns how many. */
size_t telemetry_read(uint8_t *b, size_t cap);

/** Packets dropped since the start. */
uint32_t telemetry_dropped(void);

// SPDX-License-Identifier: GPL-3.0-or-later
// The UBX protocol of u-blox receivers. Plain C, no ESP-IDF includes, so that it can be tested on the PC.
// Layouts and keys: u-blox M9 SPG 4.04 Interface description, UBX-21022436.
// No function here blocks or keeps state of its own, so all may be called from any task.
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define UBX_MAX_PAYLOAD 100 // NAV-PVT has 92; longer messages are skipped
#define UBX_OVERHEAD 8
#define UBX_CLASS_NAV 0x01
#define UBX_NAV_PVT 0x07
#define UBX_CLASS_ACK 0x05
#define UBX_ACK_ACK 0x01
#define UBX_CLASS_CFG 0x06
#define UBX_CFG_VALSET 0x8A

typedef struct {
    uint8_t frame[UBX_MAX_PAYLOAD + UBX_OVERHEAD];
    size_t len;
    uint32_t bad; // messages with a wrong checksum
} ubx_rx_t; // all zero is the start

typedef struct {
    uint8_t cls;
    uint8_t id;
    size_t len;
    const uint8_t *payload; // valid until the next ubx_rx_byte()
} ubx_msg_t;

typedef struct {
    uint32_t itow_ms; // GPS time of week of the measurement
    uint8_t fix_type; // 3: 3D
    bool usable;      // a 3D fix within the receiver's own limits
    uint8_t satellites;
    int32_t lat_e7, lon_e7; // 1e-7 degrees
    float alt_m;            // above mean sea level
    float vel_ned[3];       // m/s
    float hacc_m, vacc_m, sacc_mps; // the receiver's own estimates
} ubx_pvt_t;

/** Collect received bytes. True when b completes a good message. Text (NMEA) between messages is skipped. */
bool ubx_rx_byte(ubx_rx_t *rx, uint8_t b, ubx_msg_t *msg);

/** Build a complete message. Returns its length, or 0 if it does not fit. */
size_t ubx_frame(uint8_t *out, size_t cap, uint8_t cls, uint8_t id, const uint8_t *payload, size_t len);

/** Build the message that sets up the receiver, in its RAM only: NAV-PVT on UART1 every period_ms, no NMEA,
 * for an aircraft below 2 g. Returns its length, or 0 if it does not fit. */
size_t ubx_setup(uint8_t *out, size_t cap, uint16_t period_ms);

/** Decode NAV-PVT. False if msg is something else. */
bool ubx_pvt(const ubx_msg_t *msg, ubx_pvt_t *out);

/** Seconds from the measurement at itow_ms until now_us, when a time pulse at pps_us marked a full second.
 * False without a recent pulse. Only right when the true age is below one second. */
bool ubx_age(uint32_t itow_ms, int64_t pps_us, int64_t now_us, float *age_s);

#ifdef __cplusplus
}
#endif

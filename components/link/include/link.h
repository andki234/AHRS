// SPDX-License-Identifier: GPL-3.0-or-later
// Packet format to and from the PC. Plain C, no ESP-IDF includes.
// Frame: COBS(header, payload, CRC-16/CCITT-FALSE little endian) + 0x00.
// display/ahrs_link.py decodes these structs; change both together.
// No function here blocks or keeps state of its own, so all may be called from any task.
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define LINK_VERSION 8
#define LINK_MAX_PAYLOAD 200
#define LINK_MAX_FRAME (LINK_MAX_PAYLOAD + 12 + 2 + 3)

typedef enum {
    LINK_ATT = 1,
    LINK_RAW = 2,
    LINK_HEALTH = 3,
    LINK_MAG = 4,
    LINK_CALIB = 5,      // calib_t in use, once a second and after a change
    LINK_GNSS = 6,       // every fix, and once a second while the receiver is silent
    LINK_NAV = 7,        // about 10 Hz
    LINK_SET_CALIB = 16, // from the PC: calib_t to use and store
} link_type_t;

typedef struct __attribute__((packed)) {
    uint8_t version;
    uint8_t type;
    uint16_t seq;
    uint64_t t_us;
} link_header_t;

typedef struct __attribute__((packed)) {
    uint8_t mode; // ahrs_mode_t
    float roll_deg, pitch_deg, yaw_deg;
    float turn_dps;
    float slip;
    float tilt_sigma_deg; // the filter's own 1-sigma doubt about roll and pitch
    uint8_t heading_valid; // the filter trusts the heading in yaw_deg
    float heading_sigma_deg;
    float gyro_yaw_deg; // yaw without the corrections from compass and GPS: drifts, but never jumps
} link_att_t;

#define LINK_RAW_MAX 8

typedef struct __attribute__((packed)) {
    uint32_t first; // running number of the first sample
    uint8_t count;
    int16_t s[LINK_RAW_MAX][6]; // gyro XYZ, accel XYZ in sensor axes and counts
} link_raw_t;

typedef struct __attribute__((packed)) {
    uint8_t imu_ok;
    uint8_t who_am_i;
    uint8_t i2c_found[4]; // first addresses that answered, 0 = none
    uint32_t samples, overruns, i2c_errors, pair_errors, saturated, tx_dropped;
    float rate_hz, temp_c;
    float bias_dps[3];
    uint16_t busy_permille;  // sensor task, including I2C waiting
    uint16_t filter_max_us;  // slowest filter step in the last second
    uint32_t gaps, lost_ms;  // times that gyro samples went missing, and how much in all
    uint32_t restarts;       // sensor restarts after a fault
    float vibration_g;       // RMS per axis above some Hz
} link_health_t;

typedef struct __attribute__((packed)) {
    uint8_t ok; // 0: compass not answering, values are not valid
    float raw[3];   // gauss, sensor axes
    uint8_t calibrated;
    float field[3]; // gauss, after calibration; same as raw without one
} link_mag_t;

// What the receiver says
typedef struct __attribute__((packed)) {
    uint8_t ok;       // 0: receiver not answering, the rest is not valid
    uint8_t fix_type; // 3: 3D
    uint8_t usable;   // good enough for the filter to look at
    uint8_t satellites;
    uint8_t pps;            // the age is measured with the time pulse, not assumed
    int32_t lat_e7, lon_e7; // 1e-7 degrees
    float alt_m;            // above mean sea level
    float vel_ned[3];       // m/s
    float hacc_m, vacc_m, sacc_mps;
    float age_s; // from the measurement until the filter got it
} link_gnss_t;

// What the filter makes of it
typedef struct __attribute__((packed)) {
    uint8_t valid; // 0: the rest must not be shown
    int32_t lat_e7, lon_e7;
    float alt_m;
    float vel_ned[3]; // m/s, true north
    float pos_sigma_m;
    uint8_t air_valid;  // 0: wind and airspeed must not be shown
    float wind_ned[2];  // m/s, where the air moves to
    float airspeed_mps; // true, worked out from GPS and wind, not measured: never a guard against a stall
} link_nav_t;

/** CRC-16/CCITT-FALSE. */
uint16_t link_crc16(const uint8_t *data, size_t len);

/** Build a complete frame. Returns its length, or 0 if it does not fit. */
size_t link_frame(uint8_t *out, size_t cap, link_type_t type, uint16_t seq, uint64_t t_us, const void *payload,
                  size_t len);

typedef struct {
    uint8_t frame[LINK_MAX_FRAME];
    size_t len;
} link_rx_t; // all zero is the start

/** Collect received bytes. Returns the payload length when b completes a good frame, otherwise -1.
 * payload is valid until the next call. */
int link_rx_byte(link_rx_t *rx, uint8_t b, link_header_t *header, const uint8_t **payload);

/** Check and decode one frame without its final 0x00, in place.
 * Returns the payload length, or -1 if it is damaged or of another version. payload points into frame. */
int link_unframe(uint8_t *frame, size_t len, link_header_t *header, const uint8_t **payload);

#ifdef __cplusplus
}
#endif

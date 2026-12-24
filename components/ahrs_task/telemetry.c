// SPDX-License-Identifier: GPL-3.0-or-later
#include <math.h>
#include <stdbool.h>
#include <string.h>

#include "driver/usb_serial_jtag.h"
#include "esp_timer.h"

#include "ble_link.h"
#include "telemetry.h"

#define RAD (3.14159265f / 180.0f)

static uint16_t s_seq;
static uint32_t s_dropped;

void telemetry_send(link_type_t type, const void *payload, size_t len)
{
    uint8_t f[LINK_MAX_FRAME] = {0};
    const size_t n = link_frame(f, sizeof(f), type, s_seq++, (uint64_t)esp_timer_get_time(), payload, len);
    const bool usb = n > 0 && usb_serial_jtag_write_bytes(f, n, 0) == (int)n;
    const bool ble = n > 0 && ble_link_send(f, n);
    s_dropped += !usb || !ble;
}

void telemetry_att(const ahrs_output_t *o, const ahrs_view_t *v)
{
    float roll = 0.0f, pitch = 0.0f, yaw = 0.0f;
    link_att_t p = {.mode = (uint8_t)o->mode};
    if (o->mode != AHRS_ALIGN && o->mode != AHRS_FAIL) {
        ahrs_view_angles(o->q, &roll, &pitch, &yaw);
        const float gyro_yaw = fmodf(yaw - o->yaw_adjust / RAD + 720.0f, 360.0f);
        p.roll_deg = roll;
        p.pitch_deg = pitch;
        p.yaw_deg = yaw;
        p.turn_dps = v->turn / RAD;
        p.slip = v->slip;
        p.tilt_sigma_deg = o->tilt_sigma_deg;
        p.heading_valid = o->heading_valid;
        p.heading_sigma_deg = o->heading_sigma_deg;
        p.gyro_yaw_deg = gyro_yaw;
        if (!isfinite(roll + pitch + yaw + gyro_yaw + p.turn_dps + p.slip + p.tilt_sigma_deg + p.heading_sigma_deg)) {
            p = (link_att_t){.mode = AHRS_FAIL};
        }
    }
    telemetry_send(LINK_ATT, &p, sizeof(p));
}

void telemetry_nav(const ahrs_output_t *o)
{
    link_nav_t p = {0};
    if (o->nav_valid && isfinite(o->lat_deg + o->lon_deg) && fabs(o->lat_deg) <= 90.0 && fabs(o->lon_deg) <= 180.0 &&
        isfinite(o->alt_m + o->vel_ned[0] + o->vel_ned[1] + o->vel_ned[2] + o->pos_sigma_m)) {
        p.valid = 1;
        p.lat_e7 = (int32_t)lround(o->lat_deg * 1e7);
        p.lon_e7 = (int32_t)lround(o->lon_deg * 1e7);
        p.alt_m = o->alt_m;
        memcpy(p.vel_ned, o->vel_ned, sizeof(p.vel_ned));
        p.pos_sigma_m = o->pos_sigma_m;
        if (o->air_valid && isfinite(o->wind_ned[0] + o->wind_ned[1] + o->airspeed_mps)) {
            p.air_valid = 1;
            memcpy(p.wind_ned, o->wind_ned, sizeof(p.wind_ned));
            p.airspeed_mps = o->airspeed_mps;
        }
    }
    telemetry_send(LINK_NAV, &p, sizeof(p));
}

void telemetry_gnss(const gnss_fix_t *f)
{
    link_gnss_t p = {0};
    if (f != NULL) {
        p = (link_gnss_t){.ok = 1, .fix_type = f->pvt.fix_type, .usable = f->m.valid, .satellites = f->pvt.satellites,
                          .pps = f->pps, .lat_e7 = f->pvt.lat_e7, .lon_e7 = f->pvt.lon_e7, .alt_m = f->pvt.alt_m,
                          .hacc_m = f->pvt.hacc_m, .vacc_m = f->pvt.vacc_m, .sacc_mps = f->pvt.sacc_mps,
                          .age_s = f->m.age_s};
        memcpy(p.vel_ned, f->pvt.vel_ned, sizeof(p.vel_ned));
    }
    telemetry_send(LINK_GNSS, &p, sizeof(p));
}

void telemetry_raw(const imu_sample_t *s, int n, uint32_t first)
{
    for (int i = 0; i < n; i += LINK_RAW_MAX) {
        link_raw_t p = {.first = first + (uint32_t)i};
        p.count = (uint8_t)(n - i < LINK_RAW_MAX ? n - i : LINK_RAW_MAX);
        memcpy(p.s, &s[i], p.count * sizeof(imu_sample_t));
        telemetry_send(LINK_RAW, &p, offsetof(link_raw_t, s) + p.count * sizeof(imu_sample_t));
    }
}

size_t telemetry_read(uint8_t *b, size_t cap)
{
    const int n = usb_serial_jtag_read_bytes(b, cap, 0);
    return n > 0 ? (size_t)n : 0;
}

uint32_t telemetry_dropped(void)
{
    return s_dropped;
}

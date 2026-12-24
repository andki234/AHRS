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

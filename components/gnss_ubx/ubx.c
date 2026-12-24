// SPDX-License-Identifier: GPL-3.0-or-later
#include <string.h>

#include "ubx.h"

#define SYNC_1 0xB5
#define SYNC_2 0x62
#define HEADER 6
#define PVT_LEN 92
#define PPS_MAX_US 1500000 // one pulse may be missed, not two
#define LAYER_RAM 1
#define AIRBORNE_2G 7

static uint32_t u32(const uint8_t *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int32_t i32(const uint8_t *p)
{
    return (int32_t)u32(p);
}

static void checksum(const uint8_t *data, size_t len, uint8_t ck[2])
{
    ck[0] = 0;
    ck[1] = 0;
    for (size_t i = 0; i < len; i++) {
        ck[0] = (uint8_t)(ck[0] + data[i]);
        ck[1] = (uint8_t)(ck[1] + ck[0]);
    }
}

bool ubx_rx_byte(ubx_rx_t *rx, uint8_t b, ubx_msg_t *msg)
{
    if (rx->len == 1 && b != SYNC_2) {
        rx->len = 0; // b may be the first byte of a new start
    }
    if (rx->len == 0 && b != SYNC_1) {
        return false;
    }
    rx->frame[rx->len++] = b;
    if (rx->len < HEADER) {
        return false;
    }
    const size_t len = rx->frame[4] | (size_t)rx->frame[5] << 8;
    if (len > UBX_MAX_PAYLOAD) {
        rx->len = 0;
        return false;
    }
    if (rx->len < len + UBX_OVERHEAD) {
        return false;
    }
    rx->len = 0;
    uint8_t ck[2] = {0};
    checksum(rx->frame + 2, len + 4, ck);
    if (ck[0] != rx->frame[HEADER + len] || ck[1] != rx->frame[HEADER + len + 1]) {
        rx->bad++;
        return false;
    }
    *msg = (ubx_msg_t){.cls = rx->frame[2], .id = rx->frame[3], .len = len, .payload = rx->frame + HEADER};
    return true;
}

size_t ubx_frame(uint8_t *out, size_t cap, uint8_t cls, uint8_t id, const uint8_t *payload, size_t len)
{
    if (len > UBX_MAX_PAYLOAD || cap < len + UBX_OVERHEAD) {
        return 0;
    }
    const uint8_t head[HEADER] = {SYNC_1, SYNC_2, cls, id, (uint8_t)len, (uint8_t)(len >> 8)};
    memcpy(out, head, sizeof(head));
    memcpy(out + HEADER, payload, len);
    checksum(out + 2, len + 4, out + HEADER + len);
    return len + UBX_OVERHEAD;
}

size_t ubx_setup(uint8_t *out, size_t cap, uint16_t period_ms)
{
    const uint8_t p[] = {
        0, LAYER_RAM, 0, 0,                                                       // version, layers, reserved
        0x01, 0x00, 0x21, 0x30, (uint8_t)period_ms, (uint8_t)(period_ms >> 8),    // CFG-RATE-MEAS
        0x02, 0x00, 0x21, 0x30, 1, 0,                                             // CFG-RATE-NAV
        0x21, 0x00, 0x11, 0x20, AIRBORNE_2G,                                      // CFG-NAVSPG-DYNMODEL
        0x02, 0x00, 0x74, 0x10, 0,                                                // CFG-UART1OUTPROT-NMEA
        0x01, 0x00, 0x74, 0x10, 1,                                                // CFG-UART1OUTPROT-UBX
        0x07, 0x00, 0x91, 0x20, 1,                                                // CFG-MSGOUT-UBX_NAV_PVT_UART1
    };
    return ubx_frame(out, cap, UBX_CLASS_CFG, UBX_CFG_VALSET, p, sizeof(p));
}

bool ubx_pvt(const ubx_msg_t *msg, ubx_pvt_t *out)
{
    if (msg->cls != UBX_CLASS_NAV || msg->id != UBX_NAV_PVT || msg->len != PVT_LEN) {
        return false;
    }
    const uint8_t *p = msg->payload;
    const bool fix_ok = (p[21] & 1) != 0;
    const bool no_position = (p[78] & 1) != 0;
    *out = (ubx_pvt_t){
        .itow_ms = u32(p),
        .fix_type = p[20],
        .usable = p[20] == 3 && fix_ok && !no_position,
        .satellites = p[23],
        .lon_e7 = i32(p + 24),
        .lat_e7 = i32(p + 28),
        .alt_m = (float)i32(p + 36) * 1e-3f,
        .hacc_m = (float)u32(p + 40) * 1e-3f,
        .vacc_m = (float)u32(p + 44) * 1e-3f,
        .sacc_mps = (float)u32(p + 68) * 1e-3f,
    };
    for (int i = 0; i < 3; i++) {
        out->vel_ned[i] = (float)i32(p + 48 + 4 * i) * 1e-3f;
    }
    return true;
}

bool ubx_age(uint32_t itow_ms, int64_t pps_us, int64_t now_us, float *age_s)
{
    const int64_t since = now_us - pps_us;
    if (since < 0 || since > PPS_MAX_US) {
        return false;
    }
    const int64_t age = (since - (int64_t)(itow_ms % 1000) * 1000 + 1000000) % 1000000;
    *age_s = (float)age * 1e-6f;
    return true;
}

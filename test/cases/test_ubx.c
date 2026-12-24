// SPDX-License-Identifier: GPL-3.0-or-later
// Messages of the GPS receiver.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "ubx.h"

#include "test_cases.h"

static void put32(uint8_t *p, int32_t v)
{
    for (int i = 0; i < 4; i++) {
        p[i] = (uint8_t)((uint32_t)v >> (8 * i));
    }
}

static void make_pvt(uint8_t p[92])
{
    memset(p, 0, 92);
    put32(p, 200400);
    p[20] = 3;
    p[21] = 1;
    p[23] = 21;
    put32(p + 24, -162500000);
    put32(p + 28, 585000000);
    put32(p + 32, 60000); // above the ellipsoid: not the one to use
    put32(p + 36, 32000);
    put32(p + 40, 3400);
    put32(p + 44, 5000);
    put32(p + 48, 40000);
    put32(p + 52, -30000);
    put32(p + 56, -2000);
    put32(p + 68, 270);
}

static int feed(ubx_rx_t *rx, const uint8_t *b, size_t n, ubx_msg_t *msg)
{
    int found = 0;
    for (size_t i = 0; i < n; i++) {
        found += ubx_rx_byte(rx, b[i], msg);
    }
    return found;
}

static void test_messages(void)
{
    // Asks for the version; the checksum is from the u-blox documents, not from this code
    static const uint8_t version[] = {0xB5, 0x62, 0x0A, 0x04, 0, 0, 0x0E, 0x34};
    uint8_t f[UBX_MAX_PAYLOAD + UBX_OVERHEAD] = {0};
    CHECK(ubx_frame(f, sizeof(f), 0x0A, 0x04, version, 0) == sizeof(version));
    CHECK(memcmp(f, version, sizeof(version)) == 0);
    CHECK(ubx_frame(f, 7, 0x0A, 0x04, version, 0) == 0);

    uint8_t p[92] = {0};
    make_pvt(p);
    const size_t n = ubx_frame(f, sizeof(f), UBX_CLASS_NAV, UBX_NAV_PVT, p, sizeof(p));
    CHECK(n == 100);
    ubx_rx_t rx = {0};
    ubx_msg_t msg = {0};
    CHECK(feed(&rx, (const uint8_t *)"$GNRMC,1*2A\r\n\xB5\xB5", 14, &msg) == 0); // text, then a doubled first byte
    CHECK(feed(&rx, f, n, &msg) == 1);
    ubx_pvt_t v = {0};
    CHECK(ubx_pvt(&msg, &v) && v.usable && v.satellites == 21 && v.itow_ms == 200400);
    CHECK(v.lat_e7 == 585000000 && v.lon_e7 == -162500000);
    NEAR(v.alt_m, 32.0f, 1e-3f);
    NEAR(v.vel_ned[0], 40.0f, 1e-3f);
    NEAR(v.vel_ned[1], -30.0f, 1e-3f);
    NEAR(v.vel_ned[2], -2.0f, 1e-3f);
    NEAR(v.hacc_m, 3.4f, 1e-3f);
    NEAR(v.sacc_mps, 0.27f, 1e-4f);

    for (size_t i = 0; i < n; i++) { // no single damaged byte passes, and the next message is still found
        ubx_rx_t r = {0};
        uint8_t bad[sizeof(f)] = {0};
        memcpy(bad, f, n);
        bad[i] ^= 0x10;
        CHECK(feed(&r, bad, n, &msg) == 0);
        CHECK(feed(&r, f, n, &msg) + feed(&r, f, n, &msg) >= 1);
    }
    static const uint8_t too_long[] = {0xB5, 0x62, 1, 7, 0xFF, 0xFF};
    CHECK(feed(&rx, too_long, sizeof(too_long), &msg) == 0);
    CHECK(feed(&rx, f, n, &msg) == 1);
}

static bool usable(size_t at, uint8_t value)
{
    uint8_t p[92] = {0};
    make_pvt(p);
    p[at] = value;
    const ubx_msg_t msg = {.cls = UBX_CLASS_NAV, .id = UBX_NAV_PVT, .len = sizeof(p), .payload = p};
    ubx_pvt_t v = {0};
    return ubx_pvt(&msg, &v) && v.usable;
}

static void test_usable(void)
{
    CHECK(usable(20, 3));
    CHECK(!usable(20, 0)); // no fix
    CHECK(!usable(20, 2)); // 2D
    CHECK(!usable(20, 5)); // time only
    CHECK(!usable(21, 0)); // outside the receiver's limits
    CHECK(!usable(78, 1)); // position not valid
    const uint8_t p[92] = {0};
    const ubx_msg_t other = {.cls = UBX_CLASS_NAV, .id = 0x35, .len = 92, .payload = p};
    const ubx_msg_t cut = {.cls = UBX_CLASS_NAV, .id = UBX_NAV_PVT, .len = 84, .payload = p};
    ubx_pvt_t v = {0};
    CHECK(!ubx_pvt(&other, &v) && !ubx_pvt(&cut, &v));
}

static void test_setup(void)
{
    uint8_t f[UBX_MAX_PAYLOAD + UBX_OVERHEAD] = {0};
    const size_t n = ubx_setup(f, sizeof(f), 200);
    ubx_rx_t rx = {0};
    ubx_msg_t msg = {0};
    CHECK(feed(&rx, f, n, &msg) == 1 && msg.cls == 0x06 && msg.id == 0x8A);
    CHECK(msg.payload[1] == 1); // RAM only: the stored settings stay
    size_t at = 4;
    while (at + 4 < msg.len) { // the size of a value is in its key
        const int size = (msg.payload[at + 3] >> 4) & 7;
        CHECK(size >= 1 && size <= 3);
        at += 4 + (size <= 2 ? 1 : 2);
    }
    CHECK(at == msg.len);
    CHECK(ubx_setup(f, 20, 200) == 0);
}

static void test_age(void)
{
    float age = -1.0f;
    CHECK(ubx_age(5000, 10000000, 10080000, &age));
    NEAR(age, 0.08f, 1e-4f);
    CHECK(ubx_age(5400, 10000000, 10480000, &age));
    NEAR(age, 0.08f, 1e-4f);
    CHECK(ubx_age(5800, 11000000, 11030000, &age)); // the next pulse came first
    NEAR(age, 0.23f, 1e-4f);
    CHECK(ubx_age(5200, 10000000, 11280000, &age)); // one pulse missed
    NEAR(age, 0.08f, 1e-4f);
    CHECK(!ubx_age(5000, 10000000, 11600000, &age)); // the pulse is gone
    CHECK(!ubx_age(5000, 10000000, 9000000, &age));
}

void test_ubx(void)
{
    test_messages();
    test_usable();
    test_setup();
    test_age();
}

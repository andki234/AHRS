// SPDX-License-Identifier: GPL-3.0-or-later
// USB frames.
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include "link.h"

#include "test_cases.h"

static void test_frame(void)
{
    CHECK(link_crc16((const uint8_t *)"123456789", 9) == 0x29B1);
    uint8_t in[LINK_MAX_PAYLOAD] = {0}, f[LINK_MAX_FRAME] = {0}, d[LINK_MAX_FRAME] = {0};
    for (int fill = 0; fill < 3; fill++) {
        for (size_t i = 0; i < sizeof(in); i++) {
            in[i] = fill == 0 ? 0 : fill == 1 ? 0xFF : (uint8_t)(i % 5);
        }
        const size_t n = link_frame(f, sizeof(f), LINK_ATT, 0x1200, 7, in, sizeof(in));
        CHECK(n > 0 && f[n - 1] == 0 && memchr(f, 0, n - 1) == NULL);
        size_t w = 0;
        for (size_t i = 0; i < n - 1;) {
            const uint8_t c = f[i++];
            for (int k = 1; k < c; k++) {
                d[w++] = f[i++];
            }
            if (i < n - 1) {
                d[w++] = 0;
            }
        }
        CHECK(w == sizeof(link_header_t) + sizeof(in) + 2);
        CHECK(memcmp(d + sizeof(link_header_t), in, sizeof(in)) == 0);
        const uint16_t crc = link_crc16(d, w - 2);
        CHECK(d[w - 2] == (crc & 0xFF) && d[w - 1] == crc >> 8);
    }
    CHECK(link_frame(f, 20, LINK_ATT, 0, 0, in, 50) == 0);
}

static void test_unframe(void)
{
    uint8_t in[80] = {0}, f[LINK_MAX_FRAME] = {0}, g[LINK_MAX_FRAME] = {0};
    link_header_t h = {0};
    const uint8_t *p = NULL;
    for (size_t i = 0; i < sizeof(in); i++) {
        in[i] = (uint8_t)(i % 7);
    }
    const size_t n = link_frame(f, sizeof(f), LINK_SET_CALIB, 0x1203, 0x0123456789ABCDEFull, in, sizeof(in));
    memcpy(g, f, n);
    CHECK(link_unframe(g, n - 1, &h, &p) == (int)sizeof(in));
    CHECK(h.type == LINK_SET_CALIB && h.seq == 0x1203 && h.t_us == 0x0123456789ABCDEFull && memcmp(p, in, sizeof(in)) == 0);
    int accepted = 0;
    for (size_t i = 0; i < n - 1; i++) { // any damaged or shortened frame is refused
        memcpy(g, f, n);
        g[i] ^= 0x15;
        accepted += link_unframe(g, n - 1, &h, &p) >= 0;
        memcpy(g, f, n);
        accepted += link_unframe(g, i, &h, &p) >= 0;
    }
    CHECK(accepted == 0);
}

static void test_rx(void)
{
    const uint8_t in[3] = {7, 0, 9};
    uint8_t f[LINK_MAX_FRAME] = {0};
    link_rx_t rx = {0};
    link_header_t h = {0};
    const uint8_t *p = NULL;
    const size_t n = link_frame(f, sizeof(f), LINK_SET_CALIB, 1, 0, in, sizeof(in));
    for (int i = 0; i < 1000; i++) { // far more than fits
        CHECK(link_rx_byte(&rx, 0x55, &h, &p) == -1);
    }
    CHECK(link_rx_byte(&rx, 0, &h, &p) == -1);
    int good = 0;
    for (size_t i = 0; i < n; i++) {
        good += link_rx_byte(&rx, f[i], &h, &p) == (int)sizeof(in);
    }
    CHECK(good == 1 && h.type == LINK_SET_CALIB && memcmp(p, in, sizeof(in)) == 0);
}

void test_link(void)
{
    test_frame();
    test_unframe();
    test_rx();
}

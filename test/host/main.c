// SPDX-License-Identifier: GPL-3.0-or-later
// Runs the unit tests on the PC. "main frames" instead writes one USB frame of each kind to stdout, and
// "main calib" checks the frame on stdin that the PC program would send to the board. See run.py.
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#ifdef _WIN32
#include <fcntl.h>
#include <io.h>
#endif

#include "calib.h"
#include "link.h"

#include "test_cases.h"

static const calib_t CALIB = {
    1, 1, {0.02f, -0.01f, 0.03f}, {1.01f, 0.99f, 1.0f}, {0.4f, -0.2f, 0.1f}, {1, 0.1f, 0, 0.1f, 1, 0, 0, 0, 1}};

static bool put(link_type_t type, const void *payload, size_t len)
{
    uint8_t f[LINK_MAX_FRAME] = {0};
    const size_t n = link_frame(f, sizeof(f), type, (uint16_t)type, 5000000, payload, len);
    return n > 0 && fwrite(f, 1, n, stdout) == n;
}

static bool frames(void)
{
    const link_att_t att = {1, 10.0f, -5.0f, 90.0f, 3.0f, 0.1f, 2.0f, 1, 4.0f, 77.0f};
    const link_raw_t raw = {.first = 7, .count = 1, .s = {{1, 0, 3, 4, 5, -6}}};
    const link_health_t health = {.imu_ok = 1, .samples = 1000, .rate_hz = 417.0f, .temp_c = 25.0f, .restarts = 3,
                                  .vibration_g = 0.25f};
    const link_mag_t mag = {1, {0.1f, 0.0f, -0.4f}, 1, {0.2f, 0.0f, -0.5f}};
    const link_gnss_t gnss = {.ok = 1, .fix_type = 3, .usable = 1, .satellites = 21, .pps = 1, .lat_e7 = 585000000,
                              .lon_e7 = -162500000, .alt_m = 32.0f, .hacc_m = 3.0f, .vacc_m = 4.0f, .sacc_mps = 0.25f,
                              .age_s = 0.125f};
    const link_nav_t nav = {1, 585000000, -162500000, 900.0f, {40.0f, 30.0f, -2.0f}, 3.0f, 1, {5.0f, -4.0f}, 48.0f};
    return put(LINK_ATT, &att, sizeof(att)) && put(LINK_RAW, &raw, offsetof(link_raw_t, s) + sizeof(raw.s[0])) &&
           put(LINK_HEALTH, &health, sizeof(health)) && put(LINK_MAG, &mag, sizeof(mag)) &&
           put(LINK_CALIB, &CALIB, sizeof(CALIB)) && put(LINK_GNSS, &gnss, sizeof(gnss)) &&
           put(LINK_NAV, &nav, sizeof(nav));
}

static bool calib(void)
{
    link_rx_t rx = {0};
    link_header_t h = {0};
    const uint8_t *p = NULL;
    for (int c = getchar(); c != EOF; c = getchar()) {
        const int len = link_rx_byte(&rx, (uint8_t)c, &h, &p);
        calib_t got = {0};
        if (len >= 0 && h.type == LINK_SET_CALIB && calib_decode(&got, p, (size_t)len)) {
            // NOLINTNEXTLINE(bugprone-suspicious-memory-comparison): packed, so all bytes count
            return memcmp(&got, &CALIB, sizeof(got)) == 0;
        }
    }
    return false;
}

int main(int argc, char **argv)
{
#ifdef _WIN32
    if (_setmode(_fileno(stdin), _O_BINARY) == -1 || (argc > 1 && _setmode(_fileno(stdout), _O_BINARY) == -1)) {
        return 1;
    }
#endif
    if (argc > 1) {
        return (strcmp(argv[1], "frames") == 0 ? frames() : calib()) ? 0 : 1;
    }
    test_all();
    printf("%d checks, %d failed\n", test_checks, test_failed);
    return test_failed > 0;
}

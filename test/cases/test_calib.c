// SPDX-License-Identifier: GPL-3.0-or-later
// Calibration values.
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "calib.h"

#include "test_cases.h"

void test_calib(void)
{
    calib_t c = {0};
    float a[3] = {0.1f, 0.2f, 1.0f};
    CHECK(calib_valid(&c));
    calib_acc(&c, a);
    calib_mag(&c, a);
    CHECK(a[0] == 0.1f && a[2] == 1.0f); // not calibrated: untouched
    c = (calib_t){1, 1, {0.02f, 0, 0}, {1.01f, 1, 1}, {0.4f, 0, 0}, {1, 0.1f, 0, 0.1f, 1, 0, 0, 0, 1}};
    CHECK(calib_valid(&c));
    calib_acc(&c, a);
    NEAR(a[0], 0.0808f, 1e-5f);
    float m[3] = {0.5f, 0.2f, -0.4f};
    calib_mag(&c, m);
    NEAR(m[0], 0.12f, 1e-5f);
    NEAR(m[1], 0.21f, 1e-5f);
    calib_t d = {0};
    uint8_t b[sizeof(c)] = {0};
    memcpy(b, &c, sizeof(b));
    // NOLINTNEXTLINE(bugprone-suspicious-memory-comparison): packed, so all bytes count
    CHECK(calib_decode(&d, b, sizeof(b)) && memcmp(&d, &c, sizeof(c)) == 0);
    CHECK(!calib_decode(&d, b, sizeof(b) - 1));
    b[0] = 2;
    CHECK(!calib_decode(&d, b, sizeof(b)) && d.acc_ok == 1); // refused: the old values stay
    c.acc_offset[1] = NAN;
    CHECK(!calib_valid(&c));
    c.acc_offset[1] = 0.5f;
    CHECK(!calib_valid(&c));
    c.acc_offset[1] = 0;
    c.mag_matrix[4] = 0;
    CHECK(!calib_valid(&c));
}

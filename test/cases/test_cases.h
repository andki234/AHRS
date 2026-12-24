// SPDX-License-Identifier: GPL-3.0-or-later
// Unit tests that run both on the board (test/target) and on the PC (test/host).
#pragma once

#include <math.h>
#include <stdbool.h>

#define RAD (3.14159265f / 180.0f)

#define CHECK(c) test_check(c, __func__, __LINE__, #c)
#define NEAR(a, b, tol) CHECK(fabsf((a) - (b)) < (tol))

extern int test_checks, test_failed;

void test_check(bool ok, const char *function, int line, const char *text);

void test_att(void);
void test_link(void);
void test_calib(void);
void test_monitor(void);
void test_heading(void);
void test_ubx(void);

/** Everything above. */
void test_all(void);

// SPDX-License-Identifier: GPL-3.0-or-later
#include <stdio.h>

#include "test_cases.h"

int test_checks, test_failed;

void test_check(bool ok, const char *function, int line, const char *text)
{
    test_checks++;
    if (!ok) {
        test_failed++;
        printf("FAILED %s:%d %s\n", function, line, text);
    }
}

void test_all(void)
{
    test_att();
    test_link();
    test_calib();
    test_monitor();
    test_heading();
    test_ubx();
}

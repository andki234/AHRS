// SPDX-License-Identifier: GPL-3.0-or-later
// Shim for the PC build of ArduPilot's EKF3.
#pragma once
#include "AP_HAL_Boards.h"
#include "AP_HAL_Macros.h"
#include "Semaphores.h"
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "bench_ekf3_clock.h"
namespace AP_HAL {
static inline uint32_t millis() { return (uint32_t)(bench_ekf3_micros() / 1000); }
static inline uint32_t micros() { return (uint32_t)bench_ekf3_micros(); }
static inline uint64_t micros64() { return bench_ekf3_micros(); }
struct Util {
    int snprintf(char *b, size_t n, const char *, ...) { if (n) b[0] = 0; return 0; }
};
struct HAL { Util *util; };
}

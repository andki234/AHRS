// SPDX-License-Identifier: GPL-3.0-or-later
// Shim for the PC build of ArduPilot's EKF3.
#pragma once
#include <stdint.h>
uint64_t bench_ekf3_micros();                            // simulated time of the running instance
float bench_ekf3_param(const char *name, float value);   // value of a parameter whose default is "value"

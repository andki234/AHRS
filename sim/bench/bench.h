// SPDX-License-Identifier: GPL-3.0-or-later
// Engines that judge.c adds to its list with run.py --bench.
#pragma once
#include "ahrs_engine.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const ahrs_engine_t ahrs_engine_vqf_def, ahrs_engine_vqf, ahrs_engine_px4_def,
    ahrs_engine_px4, ahrs_engine_px4_nomag;
extern const ahrs_engine_t ahrs_engine_ekf3_def, ahrs_engine_ekf3, ahrs_engine_ekf3_nomag;

#define BENCH_ENGINES &ahrs_engine_vqf_def, &ahrs_engine_vqf, &ahrs_engine_px4_def, &ahrs_engine_px4, \
                      &ahrs_engine_px4_nomag, &ahrs_engine_ekf3_def, &ahrs_engine_ekf3, &ahrs_engine_ekf3_nomag,

#ifdef __cplusplus
}
#endif

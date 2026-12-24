// SPDX-License-Identifier: GPL-3.0-or-later
// Simple attitude observer with an explicit error budget. See engine_robust.c.
#pragma once

#include "ahrs_engine.h"

#ifdef __cplusplus
extern "C" {
#endif

extern const ahrs_engine_t ahrs_engine_robust;

#ifdef __cplusplus
}
#endif

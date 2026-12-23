// SPDX-License-Identifier: GPL-3.0-or-later
// Shim for the PC build of ArduPilot's EKF3.
#pragma once
#define WITH_SEMAPHORE(x) do {} while (0)
class HAL_Semaphore {};

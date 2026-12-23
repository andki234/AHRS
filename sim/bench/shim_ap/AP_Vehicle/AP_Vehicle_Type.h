// SPDX-License-Identifier: GPL-3.0-or-later
// Shim for the PC build of ArduPilot's EKF3.
#pragma once
#define APM_BUILD_Rover 1
#define APM_BUILD_ArduCopter 2
#define APM_BUILD_ArduPlane 3
#define APM_BUILD_ArduSub 7
#define APM_BUILD_Heli 8
#define APM_BUILD_Blimp 9
#define APM_BUILD_Replay 12
#define APM_BUILD_AP_DAL_Standalone 14
#define APM_BUILD_TYPE(x) ((x) == APM_BUILD_ArduPlane)
#define APM_BUILD_COPTER_OR_HELI 0

// SPDX-License-Identifier: GPL-3.0-or-later
// Shim for the PC build of ArduPilot's EKF3.
#pragma once
#include <AP_Common/Location.h>
#include <AP_Math/AP_Math.h>
class AP_Declination {
public:
    static bool get_mag_field_ef(float lat_deg, float lon_deg, float &intensity_gauss,
                                 float &declination_deg, float &inclination_deg);
    static Vector3f get_earth_field_ga(const Location &loc);
    static float get_declination(float lat_deg, float lon_deg);
};

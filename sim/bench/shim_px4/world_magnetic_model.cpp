// SPDX-License-Identifier: GPL-3.0-or-later
// PX4 looks up the Earth's field in a table of the real world. The simulated world has another field
// (no declination, see sim_open in simflight.c), so the table is replaced by the simulator's own values:
// a real aircraft would also have a correct table.
#include <lib/world_magnetic_model/geo_mag_declination.h>
float get_mag_declination_degrees(float, float) { return 0.0f; }
float get_mag_inclination_degrees(float, float) { return 71.565f; } // atan(0.48 / 0.16)
float get_mag_strength_gauss(float, float) { return 0.50596f; }
float get_mag_strength_tesla(float, float) { return 0.50596e-4f; }

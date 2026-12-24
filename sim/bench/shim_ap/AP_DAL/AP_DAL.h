// SPDX-License-Identifier: GPL-3.0-or-later
// Shim for the PC build of ArduPilot's EKF3.
#pragma once
// ArduPilot's data abstraction layer, reduced to one IMU, one compass and one GPS that bench_ekf3.cpp fills in.
// The methods are those that EKF3 calls on the original.
#include <AP_Common/Location.h>
#include <AP_Math/AP_Math.h>
#include <AP_Declination/AP_Declination.h>
#include <stdlib.h>

class AP_DAL_InertialSensor {
public:
    Vector3f gyro, accel, dang, dvel, zero;
    float dt = 1.0f / 417.0f;
    uint16_t get_loop_rate_hz() const { return 417; }
    float get_loop_delta_t() const { return 1.0f / 417.0f; }
    const Vector3f &get_imu_pos_offset(uint8_t) const { return zero; }
    uint8_t get_accel_count() const { return 1; }
    uint8_t get_gyro_count() const { return 1; }
    uint8_t get_first_usable_accel() const { return 0; }
    uint8_t get_first_usable_gyro() const { return 0; }
    bool use_accel(uint8_t i) const { return i == 0; }
    bool use_gyro(uint8_t i) const { return i == 0; }
    const Vector3f &get_accel(uint8_t) const { return accel; }
    const Vector3f &get_gyro(uint8_t = 0) const { return gyro; }
    bool get_delta_velocity(uint8_t, Vector3f &v, float &d) const { v = dvel; d = dt; return true; }
    bool get_delta_angle(uint8_t, Vector3f &v, float &d) const { v = dang; d = dt; return true; }
};

class AP_DAL_Baro { // no barometer
public:
    uint8_t get_primary() const { return 0; }
    uint8_t num_instances() const { return 0; }
    bool healthy(uint8_t) const { return false; }
    uint32_t get_last_update(uint8_t = 0) const { return 0; }
    float get_altitude(uint8_t = 0) const { return 0; }
    void update_calibration() {}
};

class AP_DAL_Airspeed { // no airspeed
public:
    bool healthy(uint8_t = 0) const { return false; }
    bool use(uint8_t = 0) const { return false; }
    float get_airspeed(uint8_t = 0) const { return 0; }
    uint32_t last_update_ms(uint8_t = 0) const { return 0; }
    uint8_t get_num_sensors() const { return 0; }
    uint8_t get_primary() const { return 0; }
};

class AP_DAL_Compass {
public:
    Vector3f field, zero;
    uint32_t t_us = 0;
    bool present = true;
    bool use_for_yaw(uint8_t = 0) const { return present; }
    bool healthy(uint8_t = 0) const { return present && t_us != 0; }
    const Vector3f &get_offsets(uint8_t) const { return zero; }
    bool have_scale_factor(uint8_t) const { return false; }
    bool auto_declination_enabled() const { return true; }
    uint8_t get_count() const { return present; }
    float get_declination() const { return 0.0f; }
    bool available() const { return present; }
    uint8_t get_num_enabled() const { return present; }
    bool learn_offsets_enabled() const { return false; }
    uint32_t last_update_usec(uint8_t) const { return t_us; }
    const Vector3f &get_field(uint8_t) const { return field; }
    bool consistent() const { return true; }
    uint8_t get_first_usable() const { return 0; }
};

class AP_DAL_GPS {
public:
    enum GPS_Status : uint8_t { NO_GPS, NO_FIX, GPS_OK_FIX_2D, GPS_OK_FIX_3D,
                                  GPS_OK_FIX_3D_DGPS, GPS_OK_FIX_3D_RTK_FLOAT, GPS_OK_FIX_3D_RTK_FIXED };
    GPS_Status st = NO_GPS;
    Location loc;
    Vector3f vel, zero;
    float hacc = 0, vacc = 0, sacc = 0, lag = 0.12f;
    uint32_t t_ms = 0;
    GPS_Status status(uint8_t = 0) const { return st; }
    const Location &location(uint8_t = 0) const { return loc; }
    bool have_vertical_velocity(uint8_t = 0) const { return true; }
    bool horizontal_accuracy(uint8_t, float &x) const { x = hacc; return true; }
    bool vertical_accuracy(uint8_t, float &x) const { x = vacc; return true; }
    bool speed_accuracy(uint8_t, float &x) const { x = sacc; return true; }
    uint16_t get_hdop(uint8_t = 0) const { return 80; }
    uint32_t last_message_time_ms(uint8_t = 0) const { return t_ms; }
    uint8_t num_sats(uint8_t = 0) const { return st >= GPS_OK_FIX_3D ? 12 : 0; }
    bool get_lag(uint8_t, float &s) const { s = lag; return true; }
    const Vector3f &velocity(uint8_t = 0) const { return vel; }
    bool gps_yaw_deg(uint8_t, float &, float &, uint32_t &) const { return false; }
    uint8_t num_sensors() const { return 1; }
    uint8_t primary_sensor() const { return 0; }
    const Vector3f &get_antenna_offset(uint8_t) const { return zero; }
};

class AP_DAL {
public:
    enum class FrameType : uint8_t { InitialiseFilterEKF3 = 1 << 2, UpdateFilterEKF3 = 1 << 3, LogWriteEKF3 = 1 << 5 };
    enum class Event : uint8_t {
        resetGyroBias, resetHeightDatum, setTerrainHgtStable, unsetTerrainHgtStable, requestYawReset, checkLaneSwitch,
        setSourceSet0, setSourceSet1, setSourceSet2,
    };
    enum class VehicleClass : uint8_t { UNKNOWN, GROUND, COPTER, FIXED_WING, SUBMARINE };
    enum class EKFType : uint8_t { EKF2 = 0, EKF3 = 1 };
    enum class MemoryType : uint8_t { DMA_SAFE = 0, FAST = 1 };
    uint64_t t_us = 1000000;
    bool armed = false;
    uint32_t flying_ms = 0;

    void start_frame(FrameType) {}
    uint64_t micros64() const { return t_us; }
    uint32_t micros() const { return (uint32_t)t_us; }
    uint32_t millis() const { return (uint32_t)(t_us / 1000); }
    template <typename... A> void log_event3(A &&...) {}
    template <typename... A> void log_SetOriginLLH3(A &&...) {}
    template <typename... A> void log_SetLatLng(A &&...) {}
    template <typename... A> void log_writeDefaultAirSpeed3(A &&...) {}
    template <typename... A> void log_writeEulerYawAngle(A &&...) {}
    template <typename... A> void writeOptFlowMeas(A &&...) {}
    template <typename... A> void writeExtNavData(A &&...) {}
    template <typename... A> void writeExtNavVelData(A &&...) {}
    template <typename... A> void writeWheelOdom(A &&...) {}
    template <typename... A> void writeBodyFrameOdom(A &&...) {}
    template <typename... A> void writeTerrainData(A &&...) {}
    bool ekf_low_time_remaining(EKFType, uint8_t) const { return false; }
    bool get_armed() const { return armed; }
    uint32_t available_memory() const { return 100000000; }
    int snprintf(char *b, size_t n, const char *, ...) const { if (n) b[0] = 0; return 0; }
    void *malloc_type(size_t n, MemoryType) const { return calloc(1, n); }
    void free_type(void *p, size_t, MemoryType) const { free(p); }
    AP_DAL_InertialSensor &ins() { return _ins; }
    AP_DAL_Baro &baro() { return _baro; }
    AP_DAL_GPS &gps() { return _gps; }
    AP_DAL_Airspeed *airspeed() { return nullptr; }
    AP_DAL_Compass &compass() { return _compass; }
    bool airspeed_sensor_enabled() const { return false; }
    float get_EAS2TAS() const { return 1.0f; }
    VehicleClass get_vehicle_class() const { return VehicleClass::FIXED_WING; }
    bool get_fly_forward() const { return true; }
    bool get_takeoff_expected() const { return false; }
    bool get_touchdown_expected() const { return false; }
    void set_takeoff_expected() {}
    const Vector3f &get_trim() const { return _zero; }
    const Matrix3f &get_rotation_vehicle_body_to_autopilot_body() const { return _unit; }
    const Location &get_home() const { return _gps.loc; }
    uint32_t get_time_flying_ms() const { return flying_ms; }
    bool opticalflow_enabled() const { return false; }
    bool wheelencoder_enabled() const { return false; }

private:
    AP_DAL_InertialSensor _ins;
    AP_DAL_Baro _baro;
    AP_DAL_GPS _gps;
    AP_DAL_Compass _compass;
    Vector3f _zero;
    Matrix3f _unit{1, 0, 0, 0, 1, 0, 0, 0, 1};
};
namespace AP { AP_DAL &dal(); }

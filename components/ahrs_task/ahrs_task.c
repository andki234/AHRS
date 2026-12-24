// SPDX-License-Identifier: GPL-3.0-or-later
#include <math.h>
#include <stdbool.h>
#include <stdint.h>
#include <string.h>

#include "esp_check.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "ahrs_engine.h"
#include "ahrs_view.h"
#include "calib.h"
#include "calib_store.h"
#include "engine_eskf.h"
#include "gnss_ubx.h"
#include "imu_lsm6dsox.h"
#include "imu_monitor.h"
#include "link.h"
#include "mag_lis3mdl.h"

#include "ahrs_task.h"
#include "telemetry.h"

static const char *TAG = "ahrs";

#define IMU_ADDR 0x6A
#define MAG_ADDR 0x1C
#define TASK_STACK 12288 // bytes
#define TASK_PRIORITY 17
#define TASK_CORE 1 // the system tasks are on core 0
#define POLL_MS 5
#define ATT_DIVIDER 8 // 416 Hz / 8 = 52 Hz to the display
#define NAV_DIVIDER 5 // of the attitudes: 10 Hz
#define RAD (3.14159265f / 180.0f)
#define IMU_LOST_US 100000
#define GYRO_START_MS 80   // the gyro needs 70 ms after power-on
#define RETRY_US 100000    // the engine bridges 1.2 s, so a lost sensor must be back quickly
#define SCAN_US 2000000    // look for other addresses only when it has been gone this long
#define STILL_US 2000000   // this long without movement: on the ground
#define SCAN_STEP 4        // addresses for each try, at most 5 ms each
#define STACK_LOG_US 60000000

static i2c_master_bus_handle_t s_bus; // all of this belongs to the sensor task
static imu_t s_imu;
static i2c_master_dev_handle_t s_mag;
static const ahrs_engine_t *const s_engine = &ahrs_engine_eskf;
static uint8_t s_state[8192] __attribute__((aligned(16)));
static bool s_imu_fail = true;
static ahrs_view_t s_view;
static float s_temp = NAN;   // not known until the first reading
static imu_monitor_t s_monitor;
static link_health_t s_health;
static calib_t s_calib;
static int64_t s_started_us;  // last successful start of the IMU
static int64_t s_moved_us;    // when it last turned or shook
static StaticTask_t s_task;
static StackType_t s_stack[TASK_STACK];

static void engine_reset(void)
{
    s_engine->init(s_state);
    s_view = (ahrs_view_t){0};
}

static void send_att(void)
{
    static uint32_t s_count;
    ahrs_output_t o = {0};
    s_engine->get(s_state, &o);
    if (s_imu_fail) {
        o.mode = AHRS_FAIL;
        o.nav_valid = false; // the engine's clock is the IMU, so it does not see its position grow old
    }
    telemetry_att(&o, &s_view);
    if (++s_count % NAV_DIVIDER == 0) {
        telemetry_nav(&o);
    }
}

// Lying on the ground, so that nobody is using the attitude
static bool lying_still(void)
{
    return !s_imu_fail && esp_timer_get_time() - s_moved_us > STILL_US;
}

// Sensor board: X right, Y forward, Z up. Aircraft: X forward, Y right, Z down.
static void to_body(const float s[3], float b[3])
{
    b[0] = s[1];
    b[1] = s[0];
    b[2] = -s[2];
}

// lost_s: time without samples just before this one
static void feed_filter(const imu_sample_t *s, float lost_s)
{
    float g[3] = {0}, a[3] = {0};
    for (int i = 0; i < 3; i++) {
        g[i] = s->raw[i] * (IMU_GYRO_DPS_PER_LSB * RAD);
        a[i] = s->raw[3 + i] * IMU_ACC_G_PER_LSB;
    }
    calib_acc(&s_calib, a);
    ahrs_imu_t m = {.dt = 1.0f / s_imu.rate_hz + lost_s, .temp_c = s_temp, .acc_calibrated = s_calib.acc_ok};
    to_body(g, m.gyro);
    to_body(a, m.acc);
    s_health.saturated += imu_monitor_saturated(s->raw);
    const int64_t t = esp_timer_get_time();
    if (imu_monitor_moving(&s_monitor, m.gyro, m.acc, 1.0f / s_imu.rate_hz)) {
        s_moved_us = t;
    }
    s_engine->imu(s_state, &m);
    const int64_t us = esp_timer_get_time() - t;
    if (us > s_health.filter_max_us) {
        s_health.filter_max_us = (uint16_t)(us < UINT16_MAX ? us : UINT16_MAX);
    }
    ahrs_output_t o = {0};
    s_engine->get(s_state, &o);
    if (o.mode != AHRS_ALIGN && o.mode != AHRS_FAIL) {
        ahrs_view_update(&s_view, &o, &m);
    }
}

// Which addresses answer, for the health packet. A few at a time: on a dead bus each one takes its full time.
static void scan_step(void)
{
    static uint8_t s_next = 0x08, s_found[sizeof(s_health.i2c_found)];
    static size_t s_count;
    for (int i = 0; i < SCAN_STEP; i++) {
        const esp_err_t err = i2c_master_probe(s_bus, s_next, 5);
        if (err == ESP_OK && s_count < sizeof(s_found)) {
            s_found[s_count++] = s_next;
        }
        if (++s_next == 0x78) {
            memcpy(s_health.i2c_found, s_found, sizeof(s_found));
            memset(s_found, 0, sizeof(s_found));
            s_next = 0x08;
            s_count = 0;
        }
        if (err == ESP_ERR_TIMEOUT) { // the bus is held, so the other addresses cannot answer either
            break;
        }
    }
}

static bool try_start(bool scan)
{
    (void)i2c_master_bus_reset(s_bus); // frees a bus held low by a half-finished read
    const bool ok = imu_start(&s_imu) == ESP_OK;
    if (!ok && scan) {
        scan_step();
    } else if (ok) {
        s_health.i2c_found[0] = IMU_ADDR;
    }
    s_health.who_am_i = s_imu.who_am_i;
    if (ok) { // the engine goes on where it was: in flight without GPS it could not align again
        vTaskDelay(pdMS_TO_TICKS(GYRO_START_MS));
        imu_sample_t drop[IMU_BATCH_MAX] = {0};
        int n = 1;
        for (int i = 0; i < 8 && n > 0; i++) { // not settled yet
            if (imu_read(&s_imu, drop, &n) != ESP_OK) {
                break;
            }
        }
        imu_monitor_restart(&s_monitor);
        s_moved_us = esp_timer_get_time(); // not known, so assume that it moved
        s_health.restarts += s_health.samples > 0;
    }
    s_started_us = esp_timer_get_time();
    s_imu_fail = !ok;
    return ok;
}

static void send_health(int64_t busy_us, int64_t span_us, bool ok)
{
    s_health.imu_ok = ok;
    s_health.overruns = s_imu.overruns;
    s_health.pair_errors = s_imu.pair_errors;
    s_health.rate_hz = s_imu.rate_hz;
    s_health.vibration_g = imu_monitor_vibration(&s_monitor);
    s_health.busy_permille = (uint16_t)(busy_us * 1000 / span_us);
    ahrs_output_t o = {0};
    s_engine->get(s_state, &o);
    for (int i = 0; i < 3; i++) {
        s_health.bias_dps[i] = o.gyro_bias[i] / RAD;
    }
    float temp = NAN; // an old value must not look like a new one
    if (ok && imu_temperature(&s_imu, &temp) == ESP_OK) {
        s_temp = temp;
    }
    s_health.temp_c = temp;
    s_health.tx_dropped = telemetry_dropped();
    telemetry_send(LINK_HEALTH, &s_health, sizeof(s_health));
    s_health.filter_max_us = 0;
}

static void send_no_mag(void)
{
    const link_mag_t none = {0};
    telemetry_send(LINK_MAG, &none, sizeof(none));
}

// The compass is optional: its faults never stop the gyro.
static void poll_mag(int64_t now)
{
    static bool s_ok;
    static int64_t s_next_try, s_last_data;
    if (!s_ok) {
        if (now < s_next_try) {
            return;
        }
        s_next_try = now + 1000000;
        s_ok = mag_start(s_mag) == ESP_OK;
        s_last_data = now;
        if (!s_ok) {
            send_no_mag();
        }
        return;
    }
    int16_t m[3] = {0};
    bool fresh = false;
    if (mag_read(s_mag, m, &fresh) == ESP_OK && fresh) {
        s_last_data = now;
        link_mag_t p = {.ok = 1, .calibrated = s_calib.mag_ok};
        float f[3] = {0};
        for (int i = 0; i < 3; i++) {
            f[i] = m[i] * MAG_GAUSS_PER_LSB;
        }
        memcpy(p.raw, f, sizeof(f));
        calib_mag(&s_calib, f);
        memcpy(p.field, f, sizeof(f));
        telemetry_send(LINK_MAG, &p, sizeof(p));
        if (s_calib.mag_ok && !s_imu_fail) { // uncalibrated it would pull the heading wrong
            ahrs_mag_t m_body = {0};
            to_body(f, m_body.field);
            s_engine->mag(s_state, &m_body);
        }
    } else if (now - s_last_data > IMU_LOST_US) {
        s_ok = false;
        send_no_mag();
    }
}

// GPS is optional: without it the attitude goes on, with more doubt
static void poll_gnss(void)
{
    gnss_fix_t f = {0};
    if (gnss_poll(&f)) {
        if (!s_imu_fail) { // the engine's clock stands still without the IMU
            s_engine->gnss(s_state, &f.m);
        }
        telemetry_gnss(&f);
    }
}

// Storing stops both cores for some ms and restarts alignment, so it is refused unless the board lies still.
static void set_calibration(const uint8_t *payload, size_t len)
{
    calib_t c = {0};
    if (!calib_decode(&c, payload, len)) {
        ESP_LOGW(TAG, "calibration refused: not usable");
        // NOLINTNEXTLINE(bugprone-suspicious-memory-comparison): packed, and equal bytes are what matters for flash
    } else if (memcmp(&c, &s_calib, sizeof(c)) == 0) {
        ESP_LOGI(TAG, "calibration unchanged"); // spares the flash and the alignment
    } else if (!lying_still()) {
        ESP_LOGW(TAG, "calibration refused: not lying still");
    } else {
        const esp_err_t err = calib_save(&c);
        if (err == ESP_OK) {
            s_calib = c;
            engine_reset();
        } else {
            ESP_LOGE(TAG, "calibration not saved: %s", esp_err_to_name(err));
        }
    }
    telemetry_send(LINK_CALIB, &s_calib, sizeof(s_calib)); // the PC compares this with what it sent
}

static void poll_commands(void)
{
    static link_rx_t s_rx;
    uint8_t b[64] = {0};
    const size_t got = telemetry_read(b, sizeof(b));
    for (size_t i = 0; i < got; i++) {
        link_header_t h = {0};
        const uint8_t *payload = NULL;
        const int len = link_rx_byte(&s_rx, b[i], &h, &payload);
        if (len >= 0 && h.type == LINK_SET_CALIB) {
            set_calibration(payload, (size_t)len);
        }
    }
}

// Read and use what the sensor has. False when it must be restarted.
static bool poll_imu(int64_t now, float elapsed_s)
{
    static imu_sample_t s_batch[IMU_BATCH_MAX];
    static int64_t s_last_data;
    int n = 0;
    bool stuck = false;
    if (imu_read(&s_imu, s_batch, &n) != ESP_OK) {
        s_health.i2c_errors++;
    }
    // Half a batch of words waited: more samples may do so
    const float lost = imu_monitor_missing(&s_monitor, elapsed_s, n, s_imu.rate_hz, n >= IMU_BATCH_MAX / 2);
    if (lost > 0.0f && s_health.samples > 0) {
        s_health.gaps++;
        s_health.lost_ms += (uint32_t)(lost * 1e3f);
    }
    telemetry_raw(s_batch, n, s_health.samples);
    for (int i = 0; i < n; i++) {
        stuck = imu_monitor_stuck(&s_monitor, s_batch[i].raw) || stuck;
        feed_filter(&s_batch[i], i == 0 && s_health.samples > 0 ? lost : 0.0f);
        if (++s_health.samples % ATT_DIVIDER == 0) {
            send_att();
        }
    }
    if (n > 0 || now - s_started_us < IMU_LOST_US) {
        s_last_data = now;
    }
    // Other faults are left to the engine: it recovers without a new alignment when it can
    if (now - s_last_data > IMU_LOST_US || stuck) {
        ESP_LOGE(TAG, "IMU %s", stuck ? "stuck" : "lost");
        return false;
    }
    return true;
}

static void log_stack(int64_t now)
{
    static bool s_done;
    if (!s_done && now > STACK_LOG_US) {
        s_done = true;
        ESP_LOGI(TAG, "stack: %u of %u bytes never used", (unsigned)uxTaskGetStackHighWaterMark(NULL), TASK_STACK);
    }
}

static void sensor_task(void *arg)
{
    (void)arg;
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));
    bool ok = false;
    int64_t last_try = -RETRY_US, last_poll = esp_timer_get_time(), last_health = last_poll, last_ok = 0;
    int64_t last_fail_att = 0, busy = 0;
    TickType_t wake = xTaskGetTickCount();
    uint32_t tick = 0;

    while (true) {
        ESP_ERROR_CHECK(esp_task_wdt_reset());
        const int64_t t0 = esp_timer_get_time();
        if (!ok && t0 - last_try >= RETRY_US) {
            ok = try_start(t0 - last_ok > SCAN_US);
            last_try = esp_timer_get_time();
        }
        const int64_t now = esp_timer_get_time(); // starting the sensor takes 100 ms
        if (ok) {
            ok = poll_imu(now, (float)(now - last_poll) * 1e-6f);
            last_poll = now;
            last_ok = now;
            s_imu_fail = !ok;
        }
        poll_gnss();
        if (++tick % 2 == 0) {
            poll_mag(now);
            poll_commands();
        }
        if (!ok && now - last_fail_att > 50000) {
            send_att();
            last_fail_att = now;
        }
        const int64_t t1 = esp_timer_get_time();
        busy += t1 - t0;
        if (t1 - last_health >= 1000000) {
            send_health(busy, t1 - last_health, ok);
            telemetry_send(LINK_CALIB, &s_calib, sizeof(s_calib));
            if (!gnss_answers()) {
                telemetry_gnss(NULL);
            }
            log_stack(t1);
            last_health = t1;
            busy = 0;
        }
        if (xTaskDelayUntil(&wake, pdMS_TO_TICKS(POLL_MS)) == pdFALSE) {
            vTaskDelay(1); // late: skip the missed turns, the FIFO kept the samples
            wake = xTaskGetTickCount();
        }
    }
}

esp_err_t ahrs_task_start(i2c_master_bus_handle_t bus)
{
    ESP_RETURN_ON_FALSE(s_engine->state_size <= sizeof(s_state), ESP_ERR_INVALID_SIZE, TAG, "engine state too large");
    engine_reset();
    const esp_err_t err = calib_load(&s_calib);
    if (err != ESP_OK) { // the attitude still works, and the PC is told
        ESP_LOGW(TAG, "not calibrated: %s", esp_err_to_name(err));
    }
    s_bus = bus;
    ESP_RETURN_ON_ERROR(imu_attach(&s_imu, bus, IMU_ADDR), TAG, "gyro");
    esp_err_t ret = ESP_OK;
    ESP_GOTO_ON_ERROR(mag_attach(&s_mag, bus, MAG_ADDR), no_mag, TAG, "compass");
    ESP_GOTO_ON_FALSE(xTaskCreateStaticPinnedToCore(sensor_task, "ahrs", TASK_STACK, NULL, TASK_PRIORITY, s_stack,
                                                    &s_task, TASK_CORE) != NULL,
                      ESP_ERR_INVALID_ARG, no_task, TAG, "task");
    return ESP_OK;

no_task:
    (void)i2c_master_bus_rm_device(s_mag); // the first error is the one to report
no_mag:
    (void)i2c_master_bus_rm_device(s_imu.dev);
    return ret;
}

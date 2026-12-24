// SPDX-License-Identifier: GPL-3.0-or-later
#include "calib.h"
#include "calib_store.h"
#include "driver/i2c_master.h"
#include "driver/usb_serial_jtag.h"
#include "engine_eskf.h"
#include "esp_check.h"
#include "esp_log.h"
#include "esp_task_wdt.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "imu_lsm6dsox.h"
#include "link.h"
#include "mag_lis3mdl.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

static const char *TAG = "main";

#define PIN_SDA 8
#define PIN_SCL 9
#define IMU_ADDR 0x6A
#define MAG_ADDR 0x1C
#define POLL_MS 5
#define ATT_DIVIDER 8 // 416 Hz / 8 = 52 Hz to the display
#define RAD (3.14159265f / 180.0f)
#define IMU_LOST_US 100000
#define DISPLAY_TAU_S 0.3f // smoothing of slip and turn rate
#define GYRO_START_MS 80   // the gyro needs 70 ms after power-on
#define LOST_S 0.012f      // more missing time than poll jitter can explain
#define RETRY_US 100000    // the engine bridges 1.2 s, so a lost sensor must be back quickly
#define SCAN_US 2000000    // look for other addresses only when it has been gone this long
#define STUCK_N 80         // equal values in a row on one axis; at rest the noise allows about 4
#define IMU_STACK 12288

static i2c_master_bus_handle_t s_bus;
static imu_t s_imu;
static i2c_master_dev_handle_t s_mag;
static const ahrs_engine_t *const s_engine = &ahrs_engine_eskf;
static uint8_t s_state[8192] __attribute__((aligned(16)));
static bool s_imu_fail = true;
static float s_slip, s_turn; // ball position (+ right), turn rate about the vertical in rad/s (+ right)
static float s_temp = NAN;   // not known until the first reading
static float s_owed;         // s that passed without samples and that the engine does not know of yet
static imu_sample_t s_prev;
static int s_same[6];        // equal values in a row, per axis
static float s_acc_slow[3], s_vib_var; // vibration: what is left above the slow part, g and g^2
static link_health_t s_health;
static calib_t s_calib;
static uint16_t s_seq;
static StaticTask_t s_task;
static StackType_t s_stack[IMU_STACK]; // bytes in ESP-IDF

static void send(link_type_t type, const void *payload, size_t len)
{
    uint8_t f[LINK_MAX_FRAME];
    const size_t n = link_frame(f, sizeof(f), type, s_seq++, (uint64_t)esp_timer_get_time(), payload, len);
    // Never wait: with no PC listening the sensor loop must still run
    if (n == 0 || usb_serial_jtag_write_bytes(f, n, 0) != (int)n) {
        s_health.tx_dropped++;
    }
}

static void engine_reset(void)
{
    s_engine->init(s_state);
    s_slip = s_turn = 0.0f;
}

static ahrs_mode_t engine_mode(ahrs_output_t *o)
{
    s_engine->get(s_state, o);
    return s_imu_fail ? AHRS_FAIL : o->mode;
}

static void send_att(void)
{
    ahrs_output_t o;
    const ahrs_mode_t mode = engine_mode(&o);
    link_att_t p = {.mode = (uint8_t)mode};
    if (mode != AHRS_ALIGN && mode != AHRS_FAIL) {
        const float *q = o.q;
        const float down_z = q[0] * q[0] - q[1] * q[1] - q[2] * q[2] + q[3] * q[3];
        const float ahead_n = q[0] * q[0] + q[1] * q[1] - q[2] * q[2] - q[3] * q[3];
        const float yaw = atan2f(2.0f * (q[1] * q[2] + q[0] * q[3]), ahead_n) / RAD;
        p.roll_deg = atan2f(2.0f * (q[2] * q[3] + q[0] * q[1]), down_z) / RAD;
        p.pitch_deg = asinf(fminf(1.0f, fmaxf(-1.0f, 2.0f * (q[0] * q[2] - q[1] * q[3])))) / RAD;
        p.yaw_deg = yaw < 0.0f ? yaw + 360.0f : yaw;
        p.turn_dps = s_turn / RAD;
        p.slip = s_slip;
        p.tilt_sigma_deg = o.tilt_sigma_deg;
        p.heading_valid = o.heading_valid;
        p.heading_sigma_deg = o.heading_sigma_deg;
    }
    send(LINK_ATT, &p, sizeof(p));
}

static void send_raw(const imu_sample_t *s, int n)
{
    for (int i = 0; i < n; i += LINK_RAW_MAX) {
        link_raw_t p = {.first = s_health.samples + (uint32_t)i};
        p.count = (uint8_t)(n - i < LINK_RAW_MAX ? n - i : LINK_RAW_MAX);
        memcpy(p.s, &s[i], p.count * sizeof(imu_sample_t));
        send(LINK_RAW, &p, offsetof(link_raw_t, s) + p.count * sizeof(imu_sample_t));
    }
}

// A sensor that repeats one value has stopped measuring, and only a restart cures it.
static bool sensor_stuck(const imu_sample_t *s)
{
    bool stuck = false;
    for (int i = 0; i < 6; i++) {
        const int16_t now = i < 3 ? s->gyro[i] : s->acc[i - 3];
        const int16_t before = i < 3 ? s_prev.gyro[i] : s_prev.acc[i - 3];
        s_same[i] = now == before && abs(now) <= 32000 ? s_same[i] + 1 : 0; // at full scale it is only overloaded
        stuck = stuck || s_same[i] >= STUCK_N;
    }
    s_prev = *s;
    return stuck;
}

static void measure_vibration(const float a[3], float dt)
{
    float v = 0.0f;
    for (int i = 0; i < 3; i++) {
        s_acc_slow[i] += dt / (0.05f + dt) * (a[i] - s_acc_slow[i]);
        const float d = a[i] - s_acc_slow[i];
        v += d * d / 3.0f;
    }
    s_vib_var += dt / (1.0f + dt) * (v - s_vib_var);
}

// lost_s: time without samples just before this one
static void feed_filter(const imu_sample_t *s, float lost_s)
{
    for (int i = 0; i < 3; i++) {
        if (abs(s->gyro[i]) > 32000 || abs(s->acc[i]) > 32000) {
            s_health.saturated++;
            break;
        }
    }
    // Sensor board: X right, Y forward, Z up. Aircraft: X forward, Y right, Z down.
    const float kg = IMU_GYRO_DPS_PER_LSB * RAD, ka = IMU_ACC_G_PER_LSB;
    const float g[3] = {s->gyro[1] * kg, s->gyro[0] * kg, -s->gyro[2] * kg};
    float c[3] = {s->acc[0] * ka, s->acc[1] * ka, s->acc[2] * ka};
    calib_acc(&s_calib, c);
    const ahrs_imu_t m = {
        .dt = 1.0f / s_imu.rate_hz + lost_s,
        .gyro = {g[0], g[1], g[2]},
        .acc = {c[1], c[0], -c[2]},
        .temp_c = s_temp,
        .acc_calibrated = s_calib.acc_ok,
    };
    measure_vibration(m.acc, 1.0f / s_imu.rate_hz);
    const int64_t t = esp_timer_get_time();
    s_engine->imu(s_state, &m);
    const uint16_t us = (uint16_t)(esp_timer_get_time() - t);
    if (us > s_health.filter_max_us) {
        s_health.filter_max_us = us;
    }

    ahrs_output_t o;
    s_engine->get(s_state, &o);
    if (o.mode == AHRS_ALIGN || o.mode == AHRS_FAIL) {
        return;
    }
    const float *q = o.q;
    const float d[3] = {
        2.0f * (q[1] * q[3] - q[0] * q[2]),
        2.0f * (q[2] * q[3] + q[0] * q[1]),
        q[0] * q[0] - q[1] * q[1] - q[2] * q[2] + q[3] * q[3],
    };
    float turn = 0.0f;
    for (int i = 0; i < 3; i++) {
        turn += (g[i] - o.gyro_bias[i]) * d[i];
    }
    const float lp = m.dt / (DISPLAY_TAU_S + m.dt);
    s_slip += lp * (-m.acc[1] / fmaxf(0.3f, fabsf(m.acc[2])) - s_slip);
    s_turn += lp * (turn - s_turn);
}

static void scan_bus(void)
{
    int n = 0;
    memset(s_health.i2c_found, 0, sizeof(s_health.i2c_found));
    for (uint8_t a = 0x08; a < 0x78 && n < (int)sizeof(s_health.i2c_found); a++) {
        if (i2c_master_probe(s_bus, a, 5) == ESP_OK) {
            s_health.i2c_found[n++] = a;
        }
        ESP_ERROR_CHECK(esp_task_wdt_reset());
    }
}

static bool try_start(bool scan)
{
    (void)i2c_master_bus_reset(s_bus); // frees a bus held low by a half-finished read
    const bool ok = imu_start(&s_imu) == ESP_OK;
    if (!ok && scan) {
        scan_bus();
    } else if (ok) {
        s_health.i2c_found[0] = IMU_ADDR;
    }
    s_health.who_am_i = s_imu.who_am_i;
    if (ok) { // the engine goes on where it was: in flight without GPS it could not align again
        vTaskDelay(pdMS_TO_TICKS(GYRO_START_MS));
        imu_sample_t drop[IMU_BATCH_MAX];
        int n = 1;
        for (int i = 0; i < 8 && n > 0; i++) { // not settled yet
            if (imu_read(&s_imu, drop, &n) != ESP_OK) {
                break;
            }
        }
        memset(s_same, 0, sizeof(s_same));
        s_health.restarts += s_health.samples > 0;
    }
    s_imu_fail = !ok;
    return ok;
}

static void send_health(int64_t busy_us, int64_t span_us, bool ok)
{
    s_health.imu_ok = ok;
    s_health.overruns = s_imu.overruns;
    s_health.pair_errors = s_imu.pair_errors;
    s_health.rate_hz = s_imu.rate_hz;
    s_health.vibration_g = sqrtf(s_vib_var);
    s_health.busy_permille = (uint16_t)(busy_us * 1000 / span_us);
    ahrs_output_t o;
    s_engine->get(s_state, &o);
    for (int i = 0; i < 3; i++) {
        s_health.bias_dps[i] = o.gyro_bias[i] / RAD;
    }
    float t;
    if (ok && imu_temperature(&s_imu, &t) == ESP_OK) {
        s_health.temp_c = s_temp = t;
    }
    send(LINK_HEALTH, &s_health, sizeof(s_health));
    s_health.filter_max_us = 0;
}

// The compass is optional: its faults never stop the gyro.
static void poll_mag(int64_t now)
{
    static bool ok;
    static int64_t next_try, last_data;
    if (!ok) {
        if (now < next_try) {
            return;
        }
        next_try = now + 1000000;
        ok = mag_start(s_mag) == ESP_OK;
        last_data = now;
        if (!ok) {
            const link_mag_t none = {0};
            send(LINK_MAG, &none, sizeof(none));
        }
        return;
    }
    int16_t m[3];
    bool fresh;
    if (mag_read(s_mag, m, &fresh) == ESP_OK && fresh) {
        last_data = now;
        link_mag_t p = {.ok = 1, .calibrated = s_calib.mag_ok};
        float f[3];
        for (int i = 0; i < 3; i++) {
            f[i] = m[i] * MAG_GAUSS_PER_LSB;
        }
        memcpy(p.raw, f, sizeof(f));
        calib_mag(&s_calib, f);
        memcpy(p.field, f, sizeof(f));
        send(LINK_MAG, &p, sizeof(p));
        if (s_calib.mag_ok && !s_imu_fail) { // uncalibrated it would pull the heading wrong
            const ahrs_mag_t m_body = {{f[1], f[0], -f[2]}};
            s_engine->mag(s_state, &m_body);
        }
    } else if (now - last_data > IMU_LOST_US) {
        ok = false;
    }
}

// Storing takes a few ms and restarts alignment, so this is for use on the ground only.
static void poll_commands(void)
{
    static uint8_t buf[LINK_MAX_FRAME];
    static size_t n;
    uint8_t b[64];
    const int got = usb_serial_jtag_read_bytes(b, sizeof(b), 0);
    for (int i = 0; i < got; i++) {
        if (b[i] != 0) {
            n = n < sizeof(buf) ? n + 1 : n; // an overlong frame fails its CRC
            buf[n - 1] = b[i];
            continue;
        }
        const link_header_t *h;
        const uint8_t *p;
        const int len = link_unframe(buf, n, &h, &p);
        n = 0;
        if (len != (int)sizeof(calib_t) || h->type != LINK_SET_CALIB) {
            continue;
        }
        calib_t c;
        memcpy(&c, p, sizeof(c));
        if (calib_valid(&c)) {
            const esp_err_t err = calib_save(&c);
            if (err == ESP_OK) {
                s_calib = c;
                engine_reset();
            } else {
                ESP_LOGE(TAG, "calibration not saved: %s", esp_err_to_name(err));
            }
        }
        send(LINK_CALIB, &s_calib, sizeof(s_calib)); // the PC compares this with what it sent
    }
}

// Time that passed since the last sample and that no sample covers. The engine must know, or a turn goes unseen.
static float missing_time(int n)
{
    s_owed -= (float)n / s_imu.rate_hz;
    if (n >= IMU_BATCH_MAX / 2 || s_owed <= LOST_S) { // a full batch: more samples are waiting
        return 0.0f;
    }
    const float lost = s_owed;
    s_owed = 0.0f;
    if (s_health.samples > 0) {
        s_health.gaps++;
        s_health.lost_ms += (uint32_t)(lost * 1e3f);
    }
    return lost;
}

static void imu_task(void *arg)
{
    (void)arg;
    ESP_ERROR_CHECK(esp_task_wdt_add(NULL));
    bool ok = false;
    int64_t last_data = 0, last_try = -1000000, last_health = esp_timer_get_time(), last_fail_att = 0, busy = 0;
    TickType_t wake = xTaskGetTickCount();
    imu_sample_t s[IMU_BATCH_MAX];
    uint32_t tick = 0;
    int64_t last_poll = esp_timer_get_time();

    while (true) {
        ESP_ERROR_CHECK(esp_task_wdt_reset());
        const int64_t t0 = esp_timer_get_time();
        if (!ok && t0 - last_try > RETRY_US) {
            ok = try_start(t0 - last_data > SCAN_US);
            last_try = esp_timer_get_time();
            last_data = ok ? last_try : last_data;
        }
        s_owed += (float)(t0 - last_poll) * 1e-6f;
        last_poll = t0;
        if (ok) {
            int n = 0;
            bool stuck = false;
            if (imu_read(&s_imu, s, &n) != ESP_OK) {
                s_health.i2c_errors++;
            }
            if (n > 0) {
                last_data = t0;
                const float lost = missing_time(n);
                send_raw(s, n);
                for (int i = 0; i < n; i++) {
                    stuck = sensor_stuck(&s[i]) || stuck;
                    feed_filter(&s[i], i == 0 ? lost : 0.0f);
                    if (++s_health.samples % ATT_DIVIDER == 0) {
                        send_att();
                    }
                }
            }
            // Other faults are left to the engine: it recovers without a new alignment when it can
            s_owed -= 0.002f * s_owed; // rate error and jitter must not add up
            if (t0 - last_data > IMU_LOST_US || stuck) {
                ESP_LOGE(TAG, "IMU %s", stuck ? "stuck" : "lost");
                ok = false;
                s_imu_fail = true;
            }
        }
        if (++tick % 2 == 0) {
            poll_mag(t0);
            poll_commands();
        }
        if (!ok && t0 - last_fail_att > 50000) {
            send_att();
            last_fail_att = t0;
        }
        const int64_t t1 = esp_timer_get_time();
        busy += t1 - t0;
        if (t1 - last_health >= 1000000) {
            send_health(busy, t1 - last_health, ok);
            send(LINK_CALIB, &s_calib, sizeof(s_calib));
            last_health = t1;
            busy = 0;
        }
        xTaskDelayUntil(&wake, pdMS_TO_TICKS(POLL_MS));
    }
}

void app_main(void)
{
    if (s_engine->state_size > sizeof(s_state)) {
        abort();
    }
    engine_reset();
    const esp_err_t err = calib_load(&s_calib);
    if (err != ESP_OK) { // the attitude still works, and the PC is told
        ESP_LOGW(TAG, "not calibrated: %s", esp_err_to_name(err));
    }
    usb_serial_jtag_driver_config_t usb = {.tx_buffer_size = 8192, .rx_buffer_size = 256};
    ESP_ERROR_CHECK(usb_serial_jtag_driver_install(&usb));

    const i2c_master_bus_config_t bus = {
        .i2c_port = I2C_NUM_0,
        .sda_io_num = PIN_SDA,
        .scl_io_num = PIN_SCL,
        .clk_source = I2C_CLK_SRC_DEFAULT,
        .glitch_ignore_cnt = 7,
        .flags.enable_internal_pullup = true,
    };
    ESP_ERROR_CHECK(i2c_new_master_bus(&bus, &s_bus));
    ESP_ERROR_CHECK(imu_attach(&s_imu, s_bus, IMU_ADDR));
    const i2c_device_config_t mag = {
        .dev_addr_length = I2C_ADDR_BIT_LEN_7,
        .device_address = MAG_ADDR,
        .scl_speed_hz = 400000,
    };
    ESP_ERROR_CHECK(i2c_master_bus_add_device(s_bus, &mag, &s_mag));

    if (xTaskCreateStaticPinnedToCore(imu_task, "imu", IMU_STACK, NULL, 20, s_stack, &s_task, 1) == NULL) {
        abort();
    }
}

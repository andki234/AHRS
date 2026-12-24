// SPDX-License-Identifier: GPL-3.0-or-later
#include "ahrs_engine.h"
#include "att.h"
#include "calib.h"
#include "engine_eskf.h"
#include "engine_robust.h"
#include "esp_cpu.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "link.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define RAD (3.14159265f / 180.0f)
#define DT (1.0f / 416.0f)
#define ENGINES 3
#define SPEED_STACK 16384

static int s_failed, s_checks;

#define CHECK(c)                                          \
    do {                                                  \
        s_checks++;                                       \
        if (!(c)) {                                       \
            s_failed++;                                   \
            printf("FAILED %s:%d %s\n", __func__, __LINE__, #c); \
        }                                                 \
    } while (0)
#define NEAR(a, b, tol) CHECK(fabsf((a) - (b)) < (tol))

static void gravity(float roll, float pitch, float a[3])
{
    a[0] = sinf(pitch * RAD);
    a[1] = -sinf(roll * RAD) * cosf(pitch * RAD);
    a[2] = -cosf(roll * RAD) * cosf(pitch * RAD);
}

static void run(att_t *s, const float g[3], const float a[3], float secs)
{
    for (int i = 0; i < (int)(secs / DT + 0.5f); i++) {
        att_update(s, g, a, DT);
    }
}

static void angles(const att_t *s, float *r, float *p, float *y)
{
    att_euler(s, r, p, y);
    *r /= RAD;
    *p /= RAD;
    *y /= RAD;
}

static void aligned(att_t *s, float roll, float pitch)
{
    float a[3];
    gravity(roll, pitch, a);
    att_reset(s);
    run(s, (float[3]){0}, a, 1.1f);
}

static void test_align_angles(void)
{
    static const float c[][2] = {{0, 0}, {30, 0}, {-45, 10}, {0, 20}, {10, -35}, {120, 5}};
    for (size_t i = 0; i < sizeof(c) / sizeof(c[0]); i++) {
        att_t s;
        float r, p, y;
        aligned(&s, c[i][0], c[i][1]);
        CHECK(s.mode == ATT_DEGRADED);
        angles(&s, &r, &p, &y);
        NEAR(r, c[i][0], 0.1f);
        NEAR(p, c[i][1], 0.1f);
    }
}

static void test_align_needs_stillness(void)
{
    att_t s;
    float a[3];
    gravity(0, 0, a);
    att_reset(&s);
    run(&s, (float[3]){10 * RAD, 0, 0}, a, 3.0f);
    CHECK(s.mode == ATT_ALIGN);
}

static void test_axes(void)
{
    static const float free_fall[3] = {0}; // switches levelling off
    for (int axis = 0; axis < 3; axis++) {
        att_t s;
        float r, p, y, g[3] = {0};
        aligned(&s, 0, 0);
        g[axis] = 30 * RAD;
        run(&s, g, free_fall, 1.0f);
        angles(&s, &r, &p, &y);
        NEAR(r, axis == 0 ? 30.0f : 0.0f, 0.2f);
        NEAR(p, axis == 1 ? 30.0f : 0.0f, 0.2f);
        NEAR(axis == 2 ? y : 0.0f, axis == 2 ? 30.0f : 0.0f, 0.2f);
    }
}

static void test_bias_removed(void)
{
    att_t s;
    float a[3], r, p, y;
    const float g[3] = {1.0f * RAD, -0.7f * RAD, 0.5f * RAD};
    gravity(0, 0, a);
    att_reset(&s);
    run(&s, g, a, 61.0f);
    angles(&s, &r, &p, &y);
    NEAR(r, 0.0f, 0.1f);
    NEAR(p, 0.0f, 0.1f);
    NEAR(y > 180 ? y - 360 : y, 0.0f, 0.3f);
}

static void test_levels_after_error(void)
{
    att_t s;
    float a[3], r, p, y;
    aligned(&s, 10, -5);
    gravity(0, 0, a);
    run(&s, (float[3]){0}, a, 60.0f);
    angles(&s, &r, &p, &y);
    NEAR(r, 0.0f, 1.0f);
    NEAR(p, 0.0f, 1.0f);
}

static void test_ignores_high_g(void)
{
    att_t s;
    float r, p, y;
    aligned(&s, 0, 0);
    run(&s, (float[3]){0}, (float[3]){0, -1.0f, -1.0f}, 10.0f); // 1.41 g
    angles(&s, &r, &p, &y);
    NEAR(r, 0.0f, 0.1f);
}

static void test_slip_and_turn(void)
{
    att_t s;
    float a[3];
    aligned(&s, 0, 0);
    gravity(10, 0, a); // right wing low, no turn: ball falls to the right
    run(&s, (float[3]){0, 0, 3 * RAD}, a, 2.0f);
    CHECK(s.slip > 0.1f);
    NEAR(s.turn / RAD, 3.0f, 0.3f);
}

static void test_bad_data_fails(void)
{
    att_t s;
    aligned(&s, 0, 0);
    att_update(&s, (float[3]){NAN, 0, 0}, (float[3]){0, 0, -1}, DT);
    CHECK(s.mode == ATT_FAIL);
}

static void test_frame(void)
{
    CHECK(link_crc16((const uint8_t *)"123456789", 9) == 0x29B1);
    uint8_t in[LINK_MAX_PAYLOAD], f[LINK_MAX_FRAME], d[LINK_MAX_FRAME];
    for (int fill = 0; fill < 3; fill++) {
        for (size_t i = 0; i < sizeof(in); i++) {
            in[i] = fill == 0 ? 0 : fill == 1 ? 0xFF : (uint8_t)(i % 5);
        }
        const size_t n = link_frame(f, sizeof(f), LINK_ATT, 0x1200, 7, in, sizeof(in));
        CHECK(n > 0 && f[n - 1] == 0 && memchr(f, 0, n - 1) == NULL);
        size_t w = 0;
        for (size_t i = 0; i < n - 1;) {
            const uint8_t c = f[i++];
            for (int k = 1; k < c; k++) {
                d[w++] = f[i++];
            }
            if (i < n - 1) {
                d[w++] = 0;
            }
        }
        CHECK(w == sizeof(link_header_t) + sizeof(in) + 2);
        CHECK(memcmp(d + sizeof(link_header_t), in, sizeof(in)) == 0);
        const uint16_t crc = link_crc16(d, w - 2);
        CHECK(d[w - 2] == (crc & 0xFF) && d[w - 1] == crc >> 8);
    }
    CHECK(link_frame(f, 20, LINK_ATT, 0, 0, in, 50) == 0);
}

static void test_unframe(void)
{
    uint8_t in[80], f[LINK_MAX_FRAME], g[LINK_MAX_FRAME];
    const link_header_t *h;
    const uint8_t *p;
    for (size_t i = 0; i < sizeof(in); i++) {
        in[i] = (uint8_t)(i % 7);
    }
    const size_t n = link_frame(f, sizeof(f), LINK_SET_CALIB, 3, 0, in, sizeof(in));
    memcpy(g, f, n);
    CHECK(link_unframe(g, n - 1, &h, &p) == (int)sizeof(in));
    CHECK(h->type == LINK_SET_CALIB && memcmp(p, in, sizeof(in)) == 0);
    int accepted = 0;
    for (size_t i = 0; i < n - 1; i++) { // any damaged or shortened frame is refused
        memcpy(g, f, n);
        g[i] ^= 0x15;
        accepted += link_unframe(g, n - 1, &h, &p) >= 0;
        memcpy(g, f, n);
        accepted += link_unframe(g, i, &h, &p) >= 0;
    }
    CHECK(accepted == 0);
}

static void test_calib(void)
{
    calib_t c = {0};
    float a[3] = {0.1f, 0.2f, 1.0f};
    CHECK(calib_valid(&c));
    calib_acc(&c, a);
    calib_mag(&c, a);
    CHECK(a[0] == 0.1f && a[2] == 1.0f); // not calibrated: untouched
    c = (calib_t){1, 1, {0.02f, 0, 0}, {1.01f, 1, 1}, {0.4f, 0, 0}, {1, 0.1f, 0, 0.1f, 1, 0, 0, 0, 1}};
    CHECK(calib_valid(&c));
    calib_acc(&c, a);
    NEAR(a[0], 0.0808f, 1e-5f);
    float m[3] = {0.5f, 0.2f, -0.4f};
    calib_mag(&c, m);
    NEAR(m[0], 0.12f, 1e-5f);
    NEAR(m[1], 0.21f, 1e-5f);
    c.acc_offset[1] = NAN;
    CHECK(!calib_valid(&c));
    c.acc_offset[1] = 0.5f;
    CHECK(!calib_valid(&c));
    c.acc_offset[1] = 0;
    c.mag_matrix[4] = 0;
    CHECK(!calib_valid(&c));
}

typedef struct {
    float mean_us, max_us, load, roll, true_roll;
    int mode;
    unsigned stack;
} speed_t;

static const ahrs_engine_t *s_engine;
static speed_t s_speed;
static TaskHandle_t s_main;
// One each: the memory of a task that deleted itself may still be in use for a moment
static StaticTask_t s_task[ENGINES];
static StackType_t s_stack[ENGINES][SPEED_STACK];

// Engines rightly refuse data without any noise, so add some: about one part of amp
static float noise(float amp)
{
    static uint32_t x = 2463534242u;
    x ^= x << 13;
    x ^= x >> 17;
    x ^= x << 5;
    return amp * ((float)(x >> 16) / 32768.0f - 1.0f);
}

// Rest, take-off run and a long turn with GPS and compass: enough to visit the expensive paths
static void speed_task(void *arg)
{
    static uint64_t mem[1024];
    (void)arg;
    const ahrs_engine_t *e = s_engine;
    uint64_t total = 0;
    uint32_t worst = 0;
    const float dt = 1.0f / 417.0f, g = 9.81f, turn = 3 * RAD;
    float v = 0, course = 0, bank = 0;
    double north = 0, east = 0; // m
    CHECK(e->state_size <= sizeof(mem));
    e->init(mem);
    const int samples = 417 * 90;
    for (int i = 0; i < samples; i++) {
        const float t = (float)i * dt;
        const bool run_up = t > 15 && t < 40, turning = t >= 45;
        v += run_up ? 2.0f * dt : 0;
        const float want = turning ? atanf(v * turn / g) : 0;
        const float roll_rate = fminf(0.1f, fmaxf(-0.1f, (want - bank) / dt));
        bank += roll_rate * dt;
        const float w = v > 1 ? g * tanf(bank) / v : 0;
        course += w * dt;
        north += (double)(v * cosf(course) * dt);
        east += (double)(v * sinf(course) * dt);
        const ahrs_imu_t m = {.dt = dt,
                              .gyro = {roll_rate + 0.01f + noise(2e-3f), w * sinf(bank) + noise(2e-3f),
                                       w * cosf(bank) + noise(2e-3f)},
                              .acc = {(run_up ? 2.0f / g : 0) + noise(5e-3f), noise(5e-3f),
                                      -1.0f / cosf(bank) + noise(5e-3f)},
                              .temp_c = 25,
                              .acc_calibrated = true};
        const uint32_t c0 = esp_cpu_get_cycle_count();
        e->imu(mem, &m);
        if (i % 5 == 0) {
            const float n = 0.16f * cosf(course), x = -0.16f * sinf(course);
            const ahrs_mag_t f = {{n + noise(3e-3f), x * cosf(bank) + 0.47f * sinf(bank) + noise(3e-3f),
                                   -x * sinf(bank) + 0.47f * cosf(bank) + noise(3e-3f)}};
            e->mag(mem, &f);
        }
        if (i % 83 == 0) {
            const ahrs_gnss_t p = {.valid = true, .lat_deg = 58 + north / 111320.0,
                                   .lon_deg = 15 + east / (111320.0 * 0.52992), .alt_m = 100 + noise(1),
                                   .vel_ned = {v * cosf(course), v * sinf(course), noise(0.05f)},
                                   .pos_sigma_m = 2, .vel_sigma_mps = 0.1f, .age_s = 0.0f};
            e->gnss(mem, &p);
        }
        const uint32_t c = esp_cpu_get_cycle_count() - c0;
        total += c;
        worst = c > worst ? c : worst;
        if (i % 2000 == 0) {
            vTaskDelay(pdMS_TO_TICKS(1));
        }
    }
    ahrs_output_t o;
    e->get(mem, &o);
    s_speed.mean_us = (float)total / samples / 240.0f;
    s_speed.max_us = (float)worst / 240.0f;
    s_speed.load = s_speed.mean_us * 417.0f / 1e4f;
    s_speed.roll = atan2f(2 * (o.q[2] * o.q[3] + o.q[0] * o.q[1]),
                          o.q[0] * o.q[0] - o.q[1] * o.q[1] - o.q[2] * o.q[2] + o.q[3] * o.q[3]) / RAD;
    s_speed.true_roll = bank / RAD;
    s_speed.mode = (int)o.mode;
    CHECK(o.mode != AHRS_ALIGN && o.mode != AHRS_FAIL); // otherwise the time means nothing
    s_speed.stack = SPEED_STACK - (unsigned)uxTaskGetStackHighWaterMark(NULL);
    xTaskNotifyGive(s_main); // s_speed is complete
    vTaskDelete(NULL);
}

static speed_t measure(const ahrs_engine_t *e, int i)
{
    s_engine = e;
    s_main = xTaskGetCurrentTaskHandle();
    if (xTaskCreateStaticPinnedToCore(speed_task, "speed", SPEED_STACK, NULL, 5, s_stack[i], &s_task[i], 1) == NULL) {
        abort();
    }
    (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY); // the count is always 1; run.py has a time limit
    return s_speed;
}

void app_main(void)
{
    test_align_angles();
    test_align_needs_stillness();
    test_axes();
    test_bias_removed();
    test_levels_after_error();
    test_ignores_high_g();
    test_slip_and_turn();
    test_bad_data_fails();
    test_frame();
    test_unframe();
    test_calib();

    att_t s;
    float a[3];
    aligned(&s, 5, 5);
    gravity(5, 5, a);
    const int64_t t = esp_timer_get_time();
    run(&s, (float[3]){0.1f, 0.1f, 0.1f}, a, 10.0f);
    const float us = (float)(esp_timer_get_time() - t) / 4160.0f;

    const ahrs_engine_t *const e[ENGINES] = {&ahrs_engine_baseline, &ahrs_engine_robust, &ahrs_engine_eskf};
    speed_t sp[ENGINES];
    for (int i = 0; i < ENGINES; i++) {
        sp[i] = measure(e[i], i);
    }

    while (true) { // repeated, because USB reconnects after the reset
        for (int i = 0; i < ENGINES; i++) {
            printf("SPEED %s mean_us=%.1f max_us=%.1f core_load=%.1f%% stack=%u state=%u mode=%d roll=%.1f true=%.1f\n",
                   e[i]->name, (double)sp[i].mean_us, (double)sp[i].max_us, (double)sp[i].load, sp[i].stack,
                   (unsigned)e[i]->state_size, sp[i].mode, (double)sp[i].roll, (double)sp[i].true_roll);
        }
        printf("TESTS_DONE %s checks=%d failed=%d filter_us=%.1f\n", s_failed ? "FAIL" : "PASS", s_checks, s_failed,
               (double)us);
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

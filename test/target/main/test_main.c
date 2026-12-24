// SPDX-License-Identifier: GPL-3.0-or-later
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "esp_cpu.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "ahrs_engine.h"
#include "engine_eskf.h"
#include "engine_robust.h"

#include "test_cases.h"

#define ENGINES 3
#define SPEED_STACK 16384
#define SPEED_PRIORITY 5
#define SPEED_CORE 1
#define MAX_ROLL_ERROR 5.0f // degrees, at the end of a long turn
#define MAX_LOAD 25.0f      // % of one core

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
    ahrs_output_t o = {0};
    e->get(mem, &o);
    s_speed.mean_us = (float)total / samples / 240.0f;
    s_speed.max_us = (float)worst / 240.0f;
    s_speed.load = s_speed.mean_us * 417.0f / 1e4f;
    s_speed.roll = atan2f(2 * (o.q[2] * o.q[3] + o.q[0] * o.q[1]),
                          o.q[0] * o.q[0] - o.q[1] * o.q[1] - o.q[2] * o.q[2] + o.q[3] * o.q[3]) / RAD;
    s_speed.true_roll = bank / RAD;
    s_speed.mode = (int)o.mode;
    CHECK(o.mode != AHRS_ALIGN && o.mode != AHRS_FAIL); // otherwise the time means nothing
    if (e != &ahrs_engine_baseline) { // the simple filter cannot follow a long turn
        NEAR(s_speed.roll, s_speed.true_roll, MAX_ROLL_ERROR);
    }
    CHECK(s_speed.load < MAX_LOAD);
    s_speed.stack = SPEED_STACK - (unsigned)uxTaskGetStackHighWaterMark(NULL);
    xTaskNotifyGive(s_main); // s_speed is complete
    vTaskDelete(NULL);
}

static speed_t measure(const ahrs_engine_t *e, int i)
{
    s_engine = e;
    s_main = xTaskGetCurrentTaskHandle();
    if (xTaskCreateStaticPinnedToCore(speed_task, "speed", SPEED_STACK, NULL, SPEED_PRIORITY, s_stack[i], &s_task[i],
                                      SPEED_CORE) == NULL) {
        abort();
    }
    (void)ulTaskNotifyTake(pdTRUE, portMAX_DELAY); // the count is always 1; run.py has a time limit
    return s_speed;
}

void app_main(void)
{
    test_all();

    const ahrs_engine_t *const e[ENGINES] = {&ahrs_engine_baseline, &ahrs_engine_robust, &ahrs_engine_eskf};
    speed_t sp[ENGINES] = {0};
    for (int i = 0; i < ENGINES; i++) {
        sp[i] = measure(e[i], i);
    }

    while (true) { // repeated, because USB reconnects after the reset
        for (int i = 0; i < ENGINES; i++) {
            printf("SPEED %s mean_us=%.1f max_us=%.1f core_load=%.1f%% stack=%u state=%u mode=%d roll=%.1f true=%.1f\n",
                   e[i]->name, (double)sp[i].mean_us, (double)sp[i].max_us, (double)sp[i].load, sp[i].stack,
                   (unsigned)e[i]->state_size, sp[i].mode, (double)sp[i].roll, (double)sp[i].true_roll);
        }
        printf("TESTS_DONE %s checks=%d failed=%d\n", test_failed ? "FAIL" : "PASS", test_checks, test_failed);
        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

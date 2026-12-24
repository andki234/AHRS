// SPDX-License-Identifier: GPL-3.0-or-later
// Edge cases for the robust engine that the simulator does not cover. Prints ok/FAILED per case.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engine_robust.h"

#define D (3.14159265f / 180.0f)
#define DT (1.0f / 417.0f)

static union {
    double align;
    unsigned char b[8192];
} s_mem;
static const ahrs_engine_t *const ENGINE = &ahrs_engine_robust;
static double s_r[3][3]; // truth, body to NED
static bool s_use_mag = true;
static float s_bias[3];
static double s_clock, s_mag_t, s_gps_t;
static double s_max_err, s_shown, s_worst_ratio;
static int s_failed;

static float noise(float sigma)
{
    float s = 0.0f;
    for (int i = 0; i < 12; i++) {
        s += (float)rand() / (float)RAND_MAX;
    }
    return (s - 6.0f) * sigma;
}

static void start(void)
{
    ENGINE->init(&s_mem);
    memset(s_r, 0, sizeof(s_r));
    s_r[0][0] = s_r[1][1] = s_r[2][2] = 1.0;
    memset(s_bias, 0, sizeof(s_bias));
    s_use_mag = true;
    s_clock = s_mag_t = s_gps_t = 0.0;
    s_max_err = s_shown = s_worst_ratio = 0.0;
}

static void bank(double a)
{
    const double c = cos(a), s = sin(a);
    const double m[3][3] = {{1, 0, 0}, {0, c, -s}, {0, s, c}};
    memcpy(s_r, m, sizeof(s_r));
}

static ahrs_output_t check(void)
{
    ahrs_output_t o = {0};
    ENGINE->get(&s_mem, &o);
    if (o.mode == AHRS_DEGRADED || o.mode == AHRS_INS) {
        const float *q = o.q;
        const double z[3] = {2.0 * (q[1] * q[3] - q[0] * q[2]), 2.0 * (q[2] * q[3] + q[0] * q[1]),
                             1.0 - 2.0 * (q[1] * q[1] + q[2] * q[2])};
        const double c = z[0] * s_r[2][0] + z[1] * s_r[2][1] + z[2] * s_r[2][2];
        const double e = acos(fmin(1.0, fmax(-1.0, c))) / D;
        s_max_err = isfinite(e) ? fmax(s_max_err, e) : 999.0;
        s_worst_ratio = isfinite(e) ? fmax(s_worst_ratio, e / o.tilt_sigma_deg) : 999.0;
        s_shown += 0.1;
    }
    return o;
}

// Rotate with NED rate wn, accelerate with an (g, NED), for some seconds
static ahrs_output_t fly(const double wn[3], const double an[3], double secs, float gyro_noise)
{
    ahrs_output_t o = {0};
    int n = 0;
    for (double t = 0; t < secs; t += DT, s_clock += DT) {
        ahrs_imu_t m = {.dt = DT, .temp_c = 20.0f + noise(0.05f)};
        for (int j = 0; j < 3; j++) {
            m.gyro[j] = (float)(s_r[0][j] * wn[0] + s_r[1][j] * wn[1] + s_r[2][j] * wn[2]) + s_bias[j] + noise(gyro_noise);
            m.acc[j] = (float)(s_r[0][j] * an[0] + s_r[1][j] * an[1] + s_r[2][j] * (an[2] - 1.0)) + noise(0.002f);
        }
        const double w = sqrt(wn[0] * wn[0] + wn[1] * wn[1] + wn[2] * wn[2]);
        if (w > 0) {
            const double a = w * DT, k[3] = {wn[0] / w, wn[1] / w, wn[2] / w}, c = cos(a), s = sin(a);
            for (int j = 0; j < 3; j++) {
                const double v[3] = {s_r[0][j], s_r[1][j], s_r[2][j]}, d = k[0] * v[0] + k[1] * v[1] + k[2] * v[2];
                s_r[0][j] = v[0] * c + (k[1] * v[2] - k[2] * v[1]) * s + k[0] * d * (1 - c);
                s_r[1][j] = v[1] * c + (k[2] * v[0] - k[0] * v[2]) * s + k[1] * d * (1 - c);
                s_r[2][j] = v[2] * c + (k[0] * v[1] - k[1] * v[0]) * s + k[2] * d * (1 - c);
            }
        }
        ENGINE->imu(&s_mem, &m);
        if (s_use_mag && s_clock >= s_mag_t) {
            s_mag_t += 1.0 / 80.0;
            ahrs_mag_t g = {0};
            for (int j = 0; j < 3; j++) {
                g.field[j] = (float)(s_r[0][j] * 0.17 + s_r[2][j] * 0.48) + (j == 0 ? 0.4f : 0.1f) + noise(0.0035f);
            }
            ENGINE->mag(&s_mem, &g);
        }
        if (n++ % 42 == 0) {
            o = check();
        }
    }
    return o;
}

static void result(const char *name, bool ok)
{
    printf("%-62s %s   shown %.0f s, error max %.2f deg, %.1f sigma\n", name, ok ? "ok" : "FAILED", s_shown, s_max_err,
           s_worst_ratio);
    s_failed += !ok;
}

int main(void)
{
    const double zero[3] = {0};
    const float gn = 0.055f * D;
    const double g = 9.80665;
    ahrs_output_t o = {0};
    printf("state %u bytes\n", (unsigned)ENGINE->state_size);
    if (ENGINE->state_size > sizeof(s_mem)) {
        return 1;
    }

    start();
    s_bias[0] = 5 * D, s_bias[1] = -6 * D, s_bias[2] = 4 * D;
    o = fly(zero, zero, 30, gn);
    result("rest with bias of 4 to 6 deg/s", o.mode == AHRS_DEGRADED && s_max_err < 0.5 && !o.heading_valid);

    static const double RATE[] = {0.5, 1.0, 2.0, 3.0, 6.0};
    for (int i = 0; i < 5; i++) {
        start();
        const double w[3] = {0, 0, RATE[i] * D}, b = atan(RATE[i] * D * 50 / g);
        bank(b);
        s_bias[2] = (float)(-RATE[i] * D * 0.8);
        // centripetal acceleration follows the heading: integrate in short steps
        for (int k = 0; k < 600; k++) {
            const double y = atan2(s_r[1][0], s_r[0][0]) + 0.05 * w[2];
            const double a[3] = {-sin(y) * tan(b), cos(y) * tan(b), 0};
            o = fly(w, a, 0.1, gn);
        }
        char name[80] = {0};
        snprintf(name, sizeof(name), "power-up in a smooth %.1f deg/s turn (bank %.1f) hidden, or < 3.6 deg",
                 RATE[i], b / D);
        result(name, s_shown == 0 || s_max_err < 3.0 * 1.2);
    }

    start();
    fly(zero, zero, 10, gn);
    const double fwd[3] = {0.2, 0, 0}, brake[3] = {-0.3, 0, 0};
    fly(zero, fwd, 25, gn);
    fly(zero, zero, 60, gn);
    fly(zero, brake, 16, gn);
    o = fly(zero, zero, 30, gn);
    result("smooth take-off run and braking are not rest", s_max_err < 3 && o.mode == AHRS_DEGRADED);

    start();
    fly(zero, zero, 10, gn);
    const double roll[3] = {60 * D, 0, 0}, pitch[3] = {0, 90 * D, 0};
    fly(roll, zero, 12, gn);
    fly(pitch, zero, 8, gn);
    o = fly(zero, zero, 20, gn);
    result("two full rolls and two full loops in place", s_max_err < 3 && o.mode == AHRS_DEGRADED);

    start();
    fly(zero, zero, 10, gn);
    const double fast[3] = {0, 0, 700 * D};
    fly(fast, zero, 1, gn);
    o = check();
    result("rate above the sensor range: hidden", o.mode == AHRS_FAIL);

    start();
    ahrs_imu_t m = {.dt = DT, .acc = {0, 0, -1}};
    fly(zero, zero, 5, gn);
    for (int i = 0; i < 100; i++) {
        ENGINE->imu(&s_mem, &m);
    }
    o = check();
    result("constant IMU data: hidden within 0.24 s", o.mode == AHRS_FAIL);
    o = fly(zero, zero, 5, gn);
    result("... and back at rest", o.mode == AHRS_DEGRADED);

    start();
    fly(zero, zero, 5, gn);
    const float bad_dt[] = {0.0f, -1.0f, NAN, INFINITY, 1e30f, 3600.0f};
    for (int i = 0; i < 6; i++) {
        m.dt = bad_dt[i];
        m.gyro[0] = 0.01f * (float)i;
        ENGINE->imu(&s_mem, &m);
        check();
    }
    o = check();
    result("impossible time steps: hidden", o.mode == AHRS_FAIL && isfinite(o.q[0]));
    o = fly(zero, zero, 40, gn);
    result("... and back at rest", o.mode == AHRS_DEGRADED && s_max_err < 1);

    start();
    fly(zero, zero, 5, gn);
    ahrs_mag_t mg = {{0.2f, 0, 0.4f}};
    for (int i = 0; i < 16; i++) {
        ENGINE->mag(&s_mem, &mg);
    }
    o = check();
    result("IMU silent for 0.2 s: hidden", o.mode == AHRS_FAIL);

    start();
    bool finite = true;
    for (int i = 0; i < 3000000; i++) {
        union {
            uint32_t u;
            float f;
        } x[8] = {0};
        for (int k = 0; k < 8; k++) {
            x[k].u = ((uint32_t)rand() << 30) ^ ((uint32_t)rand() << 15) ^ (uint32_t)rand();
            if (rand() % 4) {
                x[k].f = noise(k < 3 ? 3.0f : 1.0f);
            }
        }
        m = (ahrs_imu_t){.dt = rand() % 100 ? DT : x[7].f, .gyro = {x[0].f, x[1].f, x[2].f},
                         .acc = {x[3].f, x[4].f, x[5].f}, .temp_c = x[6].f};
        ENGINE->imu(&s_mem, &m);
        if (i % 5 == 0) {
            mg = (ahrs_mag_t){{x[3].f, x[4].f, x[5].f}};
            ENGINE->mag(&s_mem, &mg);
        }
        if (i % 80 == 0) {
            const ahrs_gnss_t f = {true, x[0].f, x[1].f, x[2].f, {30 * x[3].f, 30 * x[4].f, x[5].f}, 1, 0.1f, 0.1f};
            ENGINE->gnss(&s_mem, &f);
        }
        ENGINE->get(&s_mem, &o);
        const float n = o.q[0] * o.q[0] + o.q[1] * o.q[1] + o.q[2] * o.q[2] + o.q[3] * o.q[3];
        finite = finite && n > 0.99f && n < 1.01f && isfinite(o.tilt_sigma_deg) && isfinite(o.gyro_bias[0]) &&
                 isfinite(o.heading_sigma_deg) && isfinite(o.gyro_bias[1]) && isfinite(o.gyro_bias[2]) &&
                 isfinite(o.lat_deg) && isfinite(o.pos_sigma_m);
    }
    result("random bit patterns for 2 h: output always finite", finite);
    memset(&s_r, 0, sizeof(s_r));
    s_r[0][0] = s_r[1][1] = s_r[2][2] = 1.0;
    s_max_err = s_shown = s_worst_ratio = 0;
    o = fly(zero, zero, 120, gn);
    result("... and it recovers at rest", o.mode == AHRS_DEGRADED && s_max_err < 6);
    return s_failed ? 1 : 0;
}

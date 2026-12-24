// SPDX-License-Identifier: GPL-3.0-or-later
// Numerical attack: garbage of every kind, then a healthy sensor at rest. Does each engine come back, and
// is nothing unusable ever shown?   fuzz.exe [FIRST [COUNT]]     fuzz.exe long HOURS
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "engine_eskf.h"
#include "engine_robust.h"

#define CANARY 4096

static uint64_t s_seed;

static double uni(void)
{
    uint64_t z = (s_seed += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return (double)((z ^ (z >> 31)) >> 11) * 0x1.0p-53;
}

static float odd(float sane, double p)
{
    static const float BAD[] = {0.0f, -0.0f, 1e-45f, -1e-40f, 1e38f, -3.4e38f, 1e-38f, 1e19f, 7.89f, 8.63f, -8.63f,
                                39.9f, -39.9f, 100.0f, 1e6f, -1.0f};
    const double u = uni();
    if (u < p * 0.1) {
        return u < p * 0.05 ? NAN : INFINITY;
    }
    return u < p ? BAD[(int)(uni() * 16.0)] : sane;
}

static bool shown(const ahrs_output_t *o)
{
    return o->mode != AHRS_ALIGN && o->mode != AHRS_FAIL;
}

static double tilt(const ahrs_output_t *o)
{
    const double q[4] = {(double)o->q[0], (double)o->q[1], (double)o->q[2], (double)o->q[3]};
    const double x = 2.0 * (q[1] * q[3] - q[0] * q[2]), y = 2.0 * (q[2] * q[3] + q[0] * q[1]);
    return atan2(sqrt(x * x + y * y), q[0] * q[0] - q[1] * q[1] - q[2] * q[2] + q[3] * q[3]) * 57.29577951;
}

static void healthy(const ahrs_engine_t *e, void *m, unsigned k, float dt)
{
    ahrs_imu_t i = {.dt = dt, .temp_c = 25.0f};
    for (int j = 0; j < 3; j++) {
        i.gyro[j] = (float)(0.0175 * floor(6.0 * (uni() + uni() - 1.0) + 0.5) / 57.3);
        i.acc[j] = (float)((j == 2 ? -1.0 : 0.0) + 0.000244 * floor(8.0 * (uni() + uni() - 1.0) + 0.5));
    }
    e->imu(m, &i);
    if (k % 5 == 0) {
        const ahrs_mag_t g = {{0.16f + 0.003f * (float)uni(), 0.003f * (float)uni(), 0.48f + 0.003f * (float)uni()}};
        e->mag(m, &g);
    }
}

int main(int argc, char **argv)
{
    static const ahrs_engine_t *const E[2] = {&ahrs_engine_eskf, &ahrs_engine_robust};
    if (argc > 2 && strcmp(argv[1], "long") == 0) { // level, at rest, no GPS: does anything drift or stop?
        for (int e = 0; e < 2; e++) {
            unsigned char *m = calloc(1, E[e]->state_size);
            if (!m) {
                abort();
            }
            E[e]->init(m);
            double worst = 0.0, hidden = 0.0;
            const double hours = atof(argv[2]);
            for (unsigned k = 0; k < hours * 3600.0 * 417.0; k++) {
                healthy(E[e], m, k, 1.0f / 417.0f);
                if (k % 417 == 0 && k > 417 * 20) {
                    ahrs_output_t o = {0};
                    E[e]->get(m, &o);
                    hidden += !shown(&o);
                    worst = fmax(worst, tilt(&o));
                }
            }
            printf("%s: %.0f h at rest, worst tilt %.2f deg, hidden %.0f s\n", E[e]->name, hours, worst, hidden);
            free(m);
        }
        return 0;
    }
    const unsigned first = argc > 1 ? (unsigned)atoi(argv[1]) : 1, count = argc > 2 ? (unsigned)atoi(argv[2]) : 100;
    bool failed = false;
    for (int e = 0; e < 2; e++) {
        int bad_shown = 0, stuck = 0, wrong = 0, overrun = 0;
        for (unsigned n = first; n < first + count; n++) {
            s_seed = (uint64_t)n * 7919u;
            unsigned char *m = malloc(E[e]->state_size + CANARY);
            if (!m) {
                abort();
            }
            memset(m, 0xA5, E[e]->state_size + CANARY);
            E[e]->init(m);
            const double p = pow(10.0, -4.0 * uni()); // share of garbage
            for (unsigned k = 0; k < 417 * (n % 2 ? 15 : 0); k++) {
                healthy(E[e], m, k, 1.0f / 417.0f);
            }
            bool bs = false;
            for (unsigned k = 0; k < 417 * 20; k++) {
                ahrs_imu_t i = {.dt = odd(0.0024f, p * 0.2), .temp_c = odd(20.0f, p)};
                ahrs_mag_t g = {{odd(0.16f, p), odd(0.0f, p), odd(0.48f, p)}};
                ahrs_gnss_t f = {.valid = true, .lat_deg = (double)odd(58.0f, p), .lon_deg = (double)odd(15.0f, p),
                                 .alt_m = odd(100.0f, p), .pos_sigma_m = odd(1.0f, p), .vel_sigma_mps = odd(0.1f, p),
                                 .age_s = odd(0.1f, p)};
                for (int j = 0; j < 3; j++) {
                    i.gyro[j] = odd((float)(0.001 * uni()), p);
                    i.acc[j] = odd((float)(j == 2 ? -1.0 : 0.0) + (float)(0.001 * uni()), p);
                    f.vel_ned[j] = odd((float)(0.1 * uni()), p);
                }
                E[e]->imu(m, &i);
                if (k % 5 == 0) {
                    E[e]->mag(m, &g);
                }
                if (k % 83 == 0) {
                    E[e]->gnss(m, &f);
                }
                ahrs_output_t o = {0};
                E[e]->get(m, &o);
                const double q2 = (double)(o.q[0] * o.q[0] + o.q[1] * o.q[1] + o.q[2] * o.q[2] + o.q[3] * o.q[3]);
                bs = bs || (shown(&o) && (!(fabs(q2 - 1.0) < 0.01) || !isfinite(o.tilt_sigma_deg)));
                bs = bs || (o.nav_valid && !(fabs(o.lat_deg) <= 90.0 && fabs(o.lon_deg) <= 360.0));
            }
            for (unsigned k = 0; k < 417 * 240; k++) {
                healthy(E[e], m, k, 1.0f / 417.0f);
            }
            ahrs_output_t o = {0};
            E[e]->get(m, &o);
            bad_shown += bs;
            stuck += !shown(&o);
            const bool w = shown(&o) && !(tilt(&o) < 5.0);
            wrong += w;
            if (bs || !shown(&o) || w) {
                printf("%s #%u garbage %.4f: bad output shown %d, afterwards mode %d tilt %.1f sigma %.1f\n",
                       E[e]->name, n, p,
                       bs, (int)o.mode, tilt(&o), (double)o.tilt_sigma_deg);
            }
            for (int c = 0; c < CANARY; c++) {
                if (m[E[e]->state_size + (size_t)c] != 0xA5) {
                    overrun++;
                    break;
                }
            }
            free(m);
        }
        printf("SUM %s n=%u: unusable output shown %d, not back after 240 s %d, wrong after 240 s %d, overrun %d\n",
               E[e]->name, count, bad_shown, stuck, wrong, overrun);
        failed = failed || bad_shown || wrong || overrun; // an engine may choose to stay hidden
    }
    return failed;
}

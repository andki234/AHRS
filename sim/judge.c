// SPDX-License-Identifier: GPL-3.0-or-later
// Runs every linked engine on identical simulated data and compares it with the truth.
// See README.md for the meaning of the numbers.
#include <stdarg.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "ahrs_engine.h"
#include "ahrs_view.h"
#include "simflight.h"

#ifdef _WIN32
#include <process.h>
#endif

#ifdef HAVE_ESKF
extern const ahrs_engine_t ahrs_engine_eskf;
#endif
#ifdef HAVE_ROBUST
extern const ahrs_engine_t ahrs_engine_robust;
#endif
#ifdef BENCH // run.py --bench: other people's engines, see bench/
#include "bench/bench.h"
#endif

static const ahrs_engine_t *const ENGINES[] = {
    &ahrs_engine_baseline,
#ifdef HAVE_ESKF
    &ahrs_engine_eskf,
#endif
#ifdef HAVE_ROBUST
    &ahrs_engine_robust,
#endif
#ifdef BENCH
    BENCH_ENGINES
#endif
};
#define N_ENGINES ((int)(sizeof(ENGINES) / sizeof(ENGINES[0])))

#define BINS 1800 // 0.1 degree
#define EVERY 4   // outputs are judged at about 104 Hz
#define CANARY 64
#define JUMP_N 104         // one second of judged outputs
#define HEADING_WRONG 15.0 // deg, the filter's own limit for a valid heading
#define FINAL_SEEDS 20001 // for the last comparison only, never for tuning
#define MAX_CASES 2000
#define MAX_JOBS 8
#define N_DROP 3

typedef struct {
    double n, sum2, max;
    unsigned hist[BINS];
} stat_t;

static void stat_add(stat_t *s, double e)
{
    s->n++;
    s->sum2 += e * e;
    s->max = fmax(s->max, e);
    const int b = (int)(e * 10.0);
    s->hist[b < BINS ? b : BINS - 1]++;
}

static double stat_rms(const stat_t *s)
{
    return s->n > 0 ? sqrt(s->sum2 / s->n) : -1.0;
}

static double stat_p95(const stat_t *s)
{
    double c = 0.0;
    for (int i = 0; i < BINS && s->n > 0; i++) {
        c += s->hist[i];
        if (c >= 0.95 * s->n) {
            return fmin(s->max, 0.1 * (i + 1));
        }
    }
    return -1.0;
}

// One engine on one simulated run
typedef struct {
    const ahrs_engine_t *e;
    unsigned char *mem;
    ahrs_output_t out;
    double n, shown, n_sigma, sigma_sum, dishonest, hazard;
    double align_t;
    stat_t tilt, head;
    double head_dishonest;
    double n_nav, pos_sum2, pos_dishonest;
    double drop_err[N_DROP]; // position error at the end of the 10, 30, 60 s dropout, -1: none
    int drop_ok[N_DROP];     // still marked usable at that time, -1: no such dropout
    int next_drop;
} run_t;

typedef struct {
    int scenario;
    bool gps;
    unsigned seed;
} case_t;

// What is written to results.csv, in this order
typedef struct {
    char scenario[24], engine[24];
    int gps;
    unsigned seed;
    int acc_cal, mag_cal;
    double seconds, align_s, avail, tilt_rms, tilt_p95, tilt_max, sigma_mean, dishonest, hazard_s;
    double head_valid, head_rms, head_p95, head_max, head_dishonest;
    double nav_valid, pos_rms, pos_dishonest;
    double drop_err[N_DROP];
    int drop_ok[N_DROP];
} row_t;

static const char HEADER[] =
    "scenario,engine,gps,seed,acc_cal,mag_cal,seconds,align_s,avail,tilt_rms,tilt_p95,tilt_max,sigma_mean,"
    "dishonest,hazard_s,head_valid,head_rms,head_p95,head_max,head_dishonest,nav_valid,pos_rms,pos_dishonest,"
    "drop10_m,drop30_m,drop60_m,drop10_ok,drop30_ok,drop60_ok\n";

static void run_start(run_t *r, const ahrs_engine_t *e)
{
    memset(r, 0, sizeof(*r));
    r->e = e;
    r->align_t = -1.0;
    for (int i = 0; i < N_DROP; i++) {
        r->drop_err[i] = -1.0;
        r->drop_ok[i] = -1;
    }
    r->mem = malloc(e->state_size + CANARY); // malloc gives at least 8-byte alignment
    if (!r->mem) {
        abort();
    }
    memset(r->mem, 0xA5, e->state_size + CANARY); // init must not rely on zeroed memory
    e->init(r->mem);
}

static void run_end(run_t *r)
{
    for (int i = 0; i < CANARY; i++) {
        if (r->mem[r->e->state_size + (size_t)i] != 0xA5) {
            fprintf(stderr, "ERROR: engine %s writes outside its state\n", r->e->name);
            exit(3);
        }
    }
    free(r->mem);
    r->mem = NULL;
}

static bool shown(const ahrs_output_t *o)
{
    return o->mode != AHRS_ALIGN && o->mode != AHRS_FAIL;
}

// Angle between true and estimated "down", in degrees. An unusable quaternion counts as 180.
static double tilt_error(const sim_truth_t *tr, const float qf[4])
{
    const double q[4] = {(double)qf[0], (double)qf[1], (double)qf[2], (double)qf[3]};
    const double n = q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3];
    if (!(n > 0.9 && n < 1.1)) {
        return 180.0;
    }
    const double a[3] = {
        2.0 * (q[1] * q[3] - q[0] * q[2]),
        2.0 * (q[2] * q[3] + q[0] * q[1]),
        q[0] * q[0] - q[1] * q[1] - q[2] * q[2] + q[3] * q[3],
    };
    const double *b = tr->r[2];
    const double c[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    return atan2(sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]), a[0] * b[0] + a[1] * b[1] + a[2] * b[2]) / SIM_DEG;
}

static double heading_error(const sim_truth_t *tr, const float qf[4])
{
    const double q[4] = {(double)qf[0], (double)qf[1], (double)qf[2], (double)qf[3]};
    const double yaw = atan2(2.0 * (q[1] * q[2] + q[0] * q[3]), q[0] * q[0] + q[1] * q[1] - q[2] * q[2] - q[3] * q[3]);
    const double d = fabs(remainder(yaw - tr->yaw, 2.0 * SIM_PI)) / SIM_DEG;
    return isfinite(d) ? d : 180.0;
}

// Horizontal position error in metres
static double position_error(const sim_truth_t *tr, const ahrs_output_t *o)
{
    const double n = (o->lat_deg * SIM_DEG - tr->lat) * 6371000.0;
    const double e = (o->lon_deg * SIM_DEG - tr->lon) * 6371000.0 * cos(tr->lat);
    const double d = sqrt(n * n + e * e);
    return isfinite(d) ? d : 1e7;
}

static void run_judge(run_t *r, const sim_sample_t *s, const sim_info_t *info)
{
    ahrs_output_t *o = &r->out;
    r->e->get(r->mem, o);
    if (r->align_t < 0.0 && shown(o)) {
        r->align_t = s->t;
    }
    if (r->next_drop < info->n_drops && s->t >= info->drop[r->next_drop].t1) {
        const sim_span_t *d = &info->drop[r->next_drop++];
        const int k = d->t1 - d->t0 < 20.0 ? 0 : d->t1 - d->t0 < 45.0 ? 1 : 2;
        r->drop_ok[k] = o->nav_valid;
        // No number at all is not an error of thousands of kilometres
        r->drop_err[k] = o->lat_deg == 0.0 && o->lon_deg == 0.0 ? -1.0 : position_error(&s->truth, o);
    }
    if (s->t < info->t_eval) {
        return;
    }
    r->n++;
    if (shown(o)) {
        const double e = tilt_error(&s->truth, o->q);
        const double sg = isfinite(o->tilt_sigma_deg) ? (double)o->tilt_sigma_deg : -1.0;
        r->shown++;
        stat_add(&r->tilt, e);
        if (sg >= 0.0) {
            r->n_sigma++;
            r->sigma_sum += sg;
        }
        r->dishonest += sg < 0.0 || e > 3.0 * sg;
        r->hazard += e > 5.0 && (sg < 0.0 || sg < e / 3.0);
        if (o->heading_valid) {
            const double h = heading_error(&s->truth, o->q);
            stat_add(&r->head, h);
            r->head_dishonest += !(h <= 3.0 * (double)o->heading_sigma_deg);
        }
    }
    if (o->nav_valid) {
        const double p = position_error(&s->truth, o);
        r->n_nav++;
        r->pos_sum2 += p * p;
        r->pos_dishonest += !(p <= 3.0 * (double)o->pos_sigma_m);
    }
}

static double ratio(double a, double b)
{
    return b > 0.0 ? a / b : -1.0;
}

static void write_row(FILE *f, const case_t *c, const sim_info_t *info, const run_t *r)
{
    const double step = EVERY / SIM_RATE_HZ;
    fprintf(f, "%s,%s,%d,%u,%d,%d,%.1f,%.2f,%.4f,%.3f,%.3f,%.3f,%.3f,%.4f,%.2f,%.4f,%.3f,%.3f,%.3f,%.4f,%.4f,%.2f,%.4f",
            sim_scenario_name(c->scenario), r->e->name, c->gps, c->seed, info->acc_calibrated, info->mag_calibrated,
            r->n * step, r->align_t, ratio(r->shown, r->n), stat_rms(&r->tilt), stat_p95(&r->tilt),
            r->tilt.n > 0 ? r->tilt.max : -1.0, ratio(r->sigma_sum, r->n_sigma), ratio(r->dishonest, r->shown),
            r->hazard * step, ratio(r->head.n, r->n), stat_rms(&r->head), stat_p95(&r->head),
            r->head.n > 0 ? r->head.max : -1.0, ratio(r->head_dishonest, r->head.n), ratio(r->n_nav, r->n),
            r->n_nav > 0 ? sqrt(r->pos_sum2 / r->n_nav) : -1.0, ratio(r->pos_dishonest, r->n_nav));
    for (int i = 0; i < N_DROP; i++) {
        fprintf(f, ",%.2f", r->drop_err[i]);
    }
    for (int i = 0; i < N_DROP; i++) {
        fprintf(f, ",%d", r->drop_ok[i]);
    }
    fputc('\n', f);
}

static bool read_row(const char *line, row_t *w)
{
    return sscanf(line,
                  "%23[^,],%23[^,],%d,%u,%d,%d,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,%lf,"
                  "%lf,%lf,%lf,%d,%d,%d",
                  w->scenario, w->engine, &w->gps, &w->seed, &w->acc_cal, &w->mag_cal, &w->seconds, &w->align_s,
                  &w->avail, &w->tilt_rms, &w->tilt_p95, &w->tilt_max, &w->sigma_mean, &w->dishonest, &w->hazard_s,
                  &w->head_valid, &w->head_rms, &w->head_p95, &w->head_max, &w->head_dishonest, &w->nav_valid,
                  &w->pos_rms, &w->pos_dishonest, &w->drop_err[0], &w->drop_err[1], &w->drop_err[2], &w->drop_ok[0],
                  &w->drop_ok[1], &w->drop_ok[2]) == 29;
}

static void feed(const ahrs_engine_t *e, void *mem, const sim_sample_t *s)
{
    if (s->has_imu) {
        e->imu(mem, &s->imu);
    }
    if (s->has_mag) {
        e->mag(mem, &s->mag);
    }
    if (s->has_gnss) {
        e->gnss(mem, &s->gnss);
    }
}

static void trace_line(const sim_sample_t *s, const ahrs_output_t *o)
{
    const sim_truth_t *t = &s->truth;
    const double q[4] = {(double)o->q[0], (double)o->q[1], (double)o->q[2], (double)o->q[3]};
    const double roll = atan2(2.0 * (q[2] * q[3] + q[0] * q[1]), q[0] * q[0] - q[1] * q[1] - q[2] * q[2] + q[3] * q[3]);
    const double pitch = asin(fmin(1.0, fmax(-1.0, 2.0 * (q[0] * q[2] - q[1] * q[3]))));
    const double yaw = atan2(2.0 * (q[1] * q[2] + q[0] * q[3]), q[0] * q[0] + q[1] * q[1] - q[2] * q[2] - q[3] * q[3]);
    printf("%.3f,%.3f,%.3f,%.3f,%.2f,%.1f,%d,%.3f,%.3f,%.3f,%.3f,%.3f,%d,%.3f,%.3f,%.4f,%.4f,%.4f,%d,%.2f,%.2f,"
           "%.3f,%.3f,%.3f,%.4f,%.4f,%.4f\n",
           s->t, t->roll / SIM_DEG, t->pitch / SIM_DEG, t->yaw / SIM_DEG, t->airspeed, t->alt, (int)o->mode,
           roll / SIM_DEG, pitch / SIM_DEG, yaw / SIM_DEG, tilt_error(t, o->q), (double)o->tilt_sigma_deg,
           o->heading_valid, heading_error(t, o->q), (double)o->heading_sigma_deg, (double)o->gyro_bias[0] / SIM_DEG,
           (double)o->gyro_bias[1] / SIM_DEG, (double)o->gyro_bias[2] / SIM_DEG, o->nav_valid,
           o->nav_valid ? position_error(t, o) : -1.0, (double)o->pos_sigma_m, (double)s->imu.gyro[0] / SIM_DEG,
           (double)s->imu.gyro[1] / SIM_DEG, (double)s->imu.gyro[2] / SIM_DEG, (double)s->imu.acc[0],
           (double)s->imu.acc[1], (double)s->imu.acc[2]);
}

static bool engine_wanted(const ahrs_engine_t *e, const char *name)
{
    return !name || strcmp(e->name, name) == 0;
}

static void run_case(const case_t *c, const char *engine, FILE *f, bool trace)
{
    static run_t run[N_ENGINES];
    sim_t *sim = sim_open(c->scenario, c->seed, c->gps);
    int n = 0;
    for (int i = 0; i < N_ENGINES; i++) {
        if (engine_wanted(ENGINES[i], engine)) {
            run_start(&run[n++], ENGINES[i]);
        }
    }
    if (trace) {
        puts("t,roll,pitch,yaw,airspeed,alt,mode,est_roll,est_pitch,est_yaw,tilt_err,tilt_sigma,heading_valid,"
             "heading_err,heading_sigma,bias_x,bias_y,bias_z,nav_valid,pos_err,pos_sigma,gx,gy,gz,ax,ay,az");
    }
    sim_sample_t s = {0};
    for (unsigned k = 1; sim_step(sim, &s); k++) {
        for (int i = 0; i < n; i++) {
            feed(run[i].e, run[i].mem, &s);
            if (k % EVERY == 0) {
                run_judge(&run[i], &s, sim_info(sim));
            }
            if (trace && k % 20 == 0) {
                trace_line(&s, &run[i].out);
            }
        }
    }
    for (int i = 0; i < n; i++) {
        run_end(&run[i]);
        if (f) {
            write_row(f, c, sim_info(sim), &run[i]);
        }
    }
    if (f) {
        fflush(f);
    }
    sim_close(sim);
}

// ---------- one line for each part of the flight ----------

static double angle_error(double a, double b)
{
    const double d = fabs(remainder(a - b, 2.0 * SIM_PI)) / SIM_DEG;
    return isfinite(d) ? d : 180.0;
}

// What the board would send for the heading, after each compass sample: display_heading.py feeds the display with it
static void run_display(const case_t *c, const char *engine)
{
    run_t run = {0};
    for (int e = 0; e < N_ENGINES; e++) {
        if (engine_wanted(ENGINES[e], engine)) {
            run_start(&run, ENGINES[e]);
            break;
        }
    }
    if (!run.e) {
        return;
    }
    sim_t *sim = sim_open(c->scenario, c->seed, c->gps);
    const sim_info_t *info = sim_info(sim);
    sim_sample_t s = {0};
    int now = 0;
    while (sim_step(sim, &s)) {
        feed(run.e, run.mem, &s);
        while (now + 1 < info->n_phases && s.t >= info->phase[now + 1].t0) {
            now++;
        }
        if (!s.has_mag) {
            continue;
        }
        ahrs_output_t o = {0};
        run.e->get(run.mem, &o);
        float roll = 0.0f, pitch = 0.0f, yaw = 0.0f;
        ahrs_view_angles(o.q, &roll, &pitch, &yaw);
        const double gyro_yaw = (double)yaw - (double)o.yaw_adjust / SIM_DEG;
        // The compass in sensor axes: X right, Y forward, Z up
        printf("%s,%.3f,%d,%.3f,%.3f,%.2f,%.3f,%d,%.2f,%.3f,%.4f,%.4f,%.4f,%.3f\n", info->phase[now].name, s.t,
               (int)o.mode, (double)roll, (double)pitch, (double)yaw, (double)o.tilt_sigma_deg, o.heading_valid,
               (double)o.heading_sigma_deg, gyro_yaw - 360.0 * floor(gyro_yaw / 360.0), (double)s.mag.field[1],
               (double)s.mag.field[0], -(double)s.mag.field[2], s.truth.yaw / SIM_DEG);
    }
    sim_close(sim);
    run_end(&run);
}

// Wind and airspeed against the truth, once a second: air.py reads it
static void run_air(const case_t *c, const char *engine)
{
    run_t run = {0};
    for (int e = 0; e < N_ENGINES && !run.e; e++) {
        if (engine_wanted(ENGINES[e], engine)) {
            run_start(&run, ENGINES[e]);
        }
    }
    if (!run.e) {
        return;
    }
    sim_t *sim = sim_open(c->scenario, c->seed, c->gps);
    sim_sample_t s = {0};
    for (unsigned k = 1; sim_step(sim, &s); k++) {
        feed(run.e, run.mem, &s);
        if (k % (unsigned)SIM_RATE_HZ != 0) {
            continue;
        }
        ahrs_output_t o = {0};
        run.e->get(run.mem, &o);
        printf("%.0f,%d,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f,%.2f\n", s.t, o.air_valid, (double)o.airspeed_mps,
               (double)o.wind_ned[0], (double)o.wind_ned[1], (double)o.air_sigma_mps, s.truth.airspeed,
               s.truth.wind[0], s.truth.wind[1], s.truth.windy);
    }
    sim_close(sim);
    run_end(&run);
}

static void run_phases(const case_t *c, const char *engine)
{
    typedef struct {
        double n, shown, roll, pitch, tilt, wrong, hazard, head_n, head, head_wrong, head_hazard, jump;
    } part_t;
    for (int e = 0; e < N_ENGINES; e++) {
        if (!engine_wanted(ENGINES[e], engine)) {
            continue;
        }
        run_t run = {0};
        run_start(&run, ENGINES[e]);
        part_t part[SIM_MAX_PHASES] = {{0}};
        sim_t *sim = sim_open(c->scenario, c->seed, c->gps);
        const sim_info_t *info = sim_info(sim);
        sim_sample_t s = {0};
        int now = 0;
        double before[JUMP_N] = {0}; // error of the heading during the last second, 1000: not valid
        for (int i = 0; i < JUMP_N; i++) {
            before[i] = 1000.0;
        }
        for (unsigned k = 1; sim_step(sim, &s); k++) {
            feed(run.e, run.mem, &s);
            if (k % EVERY != 0) {
                continue;
            }
            while (now + 1 < info->n_phases && s.t >= info->phase[now + 1].t0) {
                now++;
            }
            ahrs_output_t o = {0};
            run.e->get(run.mem, &o);
            part_t *p = &part[now];
            p->n++;
            double *const old = &before[k / EVERY % JUMP_N];
            if (!shown(&o)) {
                *old = 1000.0;
                continue;
            }
            const double q[4] = {(double)o.q[0], (double)o.q[1], (double)o.q[2], (double)o.q[3]};
            const double tilt = tilt_error(&s.truth, o.q);
            p->shown++;
            p->tilt = fmax(p->tilt, tilt);
            p->roll = fmax(p->roll, angle_error(atan2(2.0 * (q[2] * q[3] + q[0] * q[1]),
                                                      1.0 - 2.0 * (q[1] * q[1] + q[2] * q[2])), s.truth.roll));
            p->pitch = fmax(p->pitch, angle_error(asin(fmin(1.0, fmax(-1.0, 2.0 * (q[0] * q[2] - q[1] * q[3])))),
                                                  s.truth.pitch));
            p->wrong += tilt > 5.0;
            p->hazard += tilt > 5.0 && !((double)o.tilt_sigma_deg >= tilt / 3.0);
            if (o.heading_valid) {
                p->head_n++;
                const double h = heading_error(&s.truth, o.q);
                p->head = fmax(p->head, h);
                p->head_wrong += h > HEADING_WRONG;
                p->head_hazard += h > 10.0 && !((double)o.heading_sigma_deg >= h / 3.0);
                const double yaw = atan2(2.0 * (q[1] * q[2] + q[0] * q[3]), 1.0 - 2.0 * (q[2] * q[2] + q[3] * q[3]));
                const double e1 = remainder(yaw - s.truth.yaw, 2.0 * SIM_PI) / SIM_DEG;
                if (*old < 999.0) {
                    p->jump = fmax(p->jump, fabs(remainder(e1 - *old, 360.0)));
                }
                *old = e1;
            } else {
                *old = 1000.0;
            }
        }
        for (int i = 0; i < info->n_phases; i++) {
            const part_t *p = &part[i];
            const double step = EVERY / SIM_RATE_HZ;
            printf("%s,%d,%u,%s,%s,%d,%.2f,%.4f,%.3f,%.3f,%.3f,%.2f,%.2f,%.4f,%.2f,%.2f,%.2f,%.2f\n",
                   sim_scenario_name(c->scenario), c->gps,
                   c->seed, run.e->name, info->phase[i].name, info->mag_calibrated, p->n * step, ratio(p->shown, p->n),
                   p->roll, p->pitch, p->tilt, p->wrong * step, p->hazard * step, ratio(p->head_n, p->n), p->head,
                   p->head_wrong * step, p->head_hazard * step, p->jump);
        }
        sim_close(sim);
        run_end(&run);
    }
}

// ---------- self-test: integrate the ideal IMU data separately and compare with the truth ----------

static void mat_mul(const double a[3][3], const double b[3][3], double o[3][3])
{
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            o[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
        }
    }
}

// Rotation matrix of a rotation vector
static void rot(const double v[3], double o[3][3])
{
    const double a2 = v[0] * v[0] + v[1] * v[1] + v[2] * v[2], a = sqrt(a2);
    const double s = a > 1e-9 ? sin(a) / a : 1.0, c = a > 1e-9 ? (1.0 - cos(a)) / a2 : 0.5;
    const double k[3][3] = {{0, -v[2], v[1]}, {v[2], 0, -v[0]}, {-v[1], v[0], 0}};
    double k2[3][3] = {0};
    mat_mul(k, k, k2);
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            o[i][j] = (i == j) + s * k[i][j] + c * k2[i][j];
        }
    }
}

static uint64_t hash(uint64_t h, const void *p, size_t n)
{
    for (const unsigned char *c = p; n--; c++) {
        h = (h ^ *c) * 1099511628211ULL;
    }
    return h;
}

static bool selftest_one(int scenario, unsigned seed)
{
    const double dt = 1.0 / SIM_RATE_HZ;
    sim_t *sim = sim_open(scenario, seed, true), *twin = sim_open(scenario, seed, false);
    double turn_n = 0;
    double r[3][3] = {{0}}, v[3] = {0}, p[3] = {0}, lat0 = 0, lon0 = 0, alt0 = 0;
    double att = 0, vel = 0, pos = 0, side = 0, turn = 0, yaw0 = 0;
    bool same = true;
    sim_sample_t s = {0}, w = {0};
    uint64_t h = 1469598103934665603ULL, h2 = h;
    for (unsigned k = 0; sim_step(sim, &s); k++) {
        // The same seed without GPS must give the same flight and the same IMU data
        same = sim_step(twin, &w) && same;
        h = hash(hash(h, &s.imu, sizeof(s.imu)), &s.truth, sizeof(s.truth));
        h2 = hash(hash(h2, &w.imu, sizeof(w.imu)), &w.truth, sizeof(w.truth));
        const sim_truth_t *t = &s.truth;
        const double coslat = cos(t->lat);
        if (k == 0) {
            memcpy(r, t->r, sizeof(r));
            memcpy(v, t->vel, sizeof(v));
            lat0 = t->lat;
            lon0 = t->lon;
            alt0 = t->alt;
            yaw0 = t->yaw;
            continue;
        }
        const double a[3] = {t->w[0] * dt, t->w[1] * dt, t->w[2] * dt};
        const double half[3] = {0.5 * a[0], 0.5 * a[1], 0.5 * a[2]};
        double d[3][3] = {0}, m[3][3] = {0}, n[3][3] = {0};
        rot(half, d);
        mat_mul(r, d, m); // attitude in the middle of the interval turns the force to NED
        for (int i = 0; i < 3; i++) {
            const double acc = SIM_G * (m[i][0] * t->f[0] + m[i][1] * t->f[1] + m[i][2] * t->f[2] + (i == 2));
            p[i] += v[i] * dt + 0.5 * acc * dt * dt;
            v[i] += acc * dt;
        }
        rot(a, d);
        mat_mul(r, d, n);
        memcpy(r, n, sizeof(r));

        double e2 = 0;
        for (int i = 0; i < 3; i++) {
            vel = fmax(vel, fabs(v[i] - t->vel[i]));
            for (int j = 0; j < 3; j++) {
                e2 += (r[i][j] - t->r[i][j]) * (r[i][j] - t->r[i][j]);
            }
        }
        att = fmax(att, sqrt(e2 / 2.0) / SIM_DEG);
        // Radii of WGS-84, written independently of the simulator
        const double b2a2 = 1.0 - 6.69437999014e-3, sl = sin(t->lat);
        const double den = sqrt(1.0 - 6.69437999014e-3 * sl * sl);
        const double pn = (t->lat - lat0) * (6378137.0 * b2a2 / (den * den * den) + t->alt);
        const double pe = (t->lon - lon0) * (6378137.0 / den + t->alt) * coslat;
        pos = fmax(pos, fabs(p[2] + t->alt - alt0));
        // Plane comparison only near the start: longitude lines converge
        if (fabs(pn) < 2000.0 && fabs(pe) < 2000.0) {
            pos = fmax(pos, fmax(fabs(pn - p[0]), fabs(pe - p[1])));
        }
        // In a steady 45 degree bank the mean turn rate must be g tan(bank) / V and the ball centred
        const double yr = remainder(t->yaw - yaw0, 2.0 * SIM_PI) / dt;
        yaw0 = t->yaw;
        if (strcmp(sim_scenario_name(scenario), "steep") == 0 && fabs(t->roll) > 40.0 * SIM_DEG) {
            side += t->f[1];
            turn += (yr - SIM_G * tan(t->roll) / t->airspeed) / SIM_DEG;
            turn_n++;
        }
    }
    turn = turn_n > 0 ? fabs(turn / turn_n) : 0.0;
    side = turn_n > 0 ? fabs(side / turn_n) : 0.0;
    same = same && h == h2;
    const double secs = sim_info(sim)->t_end;
    sim_close(sim);
    sim_close(twin);
    const bool ok = att < 0.005 && vel < 0.05 && pos < 4.0 && same && side < 0.01 && turn < 0.15;
    printf("%-10s %6.0f s  attitude %.5f deg  velocity %.4f m/s  position %.3f m  repeatable %s  %s\n",
           sim_scenario_name(scenario), secs, att, vel, pos, same ? "yes" : "NO", ok ? "ok" : "FAILED");
    if (turn_n > 0) {
        printf("%-10s in the 45 degree bank: mean side force %.4f g, turn rate off by %.3f deg/s\n", "", side, turn);
    }
    return ok;
}

// Measured size of the sensor errors, so that a slip in the models is noticed
static bool selftest_sensors(void)
{
    enum { KEEP = 200 };
    static sim_truth_t past[KEEP];
    double gd = 0, ad = 0, nd = 0, av = 0, nv = 0, pe = 0, ve = 0, ve_now = 0, ng = 0, lat_lo = 1, lat_hi = 0, az = 0;
    for (unsigned seed = 1; seed <= 20; seed++) {
        sim_t *sim = sim_open(4, seed, true); // turn: velocity changes, so a wrong latency shows
        sim_sample_t s = {0}, old = {0};
        double lp = 0;
        for (unsigned k = 0; sim_step(sim, &s); k++) {
            past[k % KEEP] = s.truth;
            if (s.t > sim_info(sim)->t_eval) { // vibration left in the samples
                const double f = (double)s.imu.acc[2] - s.truth.f[2];
                lp += 0.01 * (f - lp);
                av += (f - lp) * (f - lp);
                nv++;
            }
            if (s.has_gnss && s.gnss.valid && k > KEEP) {
                const unsigned back = (unsigned)((double)s.gnss.age_s * SIM_RATE_HZ + 0.5);
                const sim_truth_t *t = &past[(k - back) % KEEP];
                const double n = (s.gnss.lat_deg * SIM_DEG - t->lat) * 6371000.0;
                const double e = (s.gnss.lon_deg * SIM_DEG - t->lon) * 6371000.0 * cos(t->lat);
                pe += n * n + e * e;
                for (int i = 0; i < 2; i++) {
                    ve += pow((double)s.gnss.vel_ned[i] - t->vel[i], 2) / 2.0;
                    ve_now += pow((double)s.gnss.vel_ned[i] - s.truth.vel[i], 2) / 2.0;
                }
                lat_lo = fmin(lat_lo, (double)s.gnss.age_s);
                lat_hi = fmax(lat_hi, (double)s.gnss.age_s);
                ng++;
            }
        }
        sim_close(sim);

        sim = sim_open(1, seed, false); // rest: at least 20 s with the engine off
        for (unsigned k = 0; sim_step(sim, &s) && s.t < 20.0; k++) {
            if (k > 0) {
                gd += pow((double)(s.imu.gyro[0] - old.imu.gyro[0]) / SIM_DEG, 2);
                ad += pow((double)(s.imu.acc[0] - old.imu.acc[0]) * 1000.0, 2);
                az += (double)s.imu.acc[2];
                nd++;
            }
            old = s;
        }
        sim_close(sim);
    }
    az /= nd;
    gd = sqrt(gd / nd / 2.0);
    ad = sqrt(ad / nd / 2.0);
    av = sqrt(av / nv);
    pe = sqrt(pe / ng);
    ve = sqrt(ve / ng);
    ve_now = sqrt(ve_now / ng);
    const bool ok = fabs(gd - 0.055) < 0.004 && fabs(ad - 1.59) < 0.05 && fabs(az + 1.0) < 0.05 &&
                    av > 0.03 && av < 0.3 &&
                    pe > 0.6 && pe < 1.4 && ve < 0.08 && ve_now > 2.0 * ve && lat_lo > 0.075 && lat_hi < 0.155;
    printf("sensors: gyro noise %.3f deg/s (0.055), accel noise %.2f mg (1.59), z at rest %.3f g, "
           "vibration %.2f g rms\n"
           "GPS: position %.2f m rms, velocity %.3f m/s rms at its own time, %.3f at delivery, age %.3f-%.3f s  %s\n",
           gd, ad, az, av, pe, ve, ve_now, lat_lo, lat_hi, ok ? "ok" : "FAILED");
    return ok;
}

static int selftest(void)
{
    puts("Largest difference between the truth and a separate integration of the ideal IMU data:");
    bool ok = true;
    for (int i = 0; i < sim_scenario_count(); i++) {
        if (strncmp(sim_scenario_name(i), "any_log", 7) != 0) { // those need a file from igc.py
            ok = selftest_one(i, 5) && ok;
        }
    }
    ok = selftest_sensors() && ok;
    // Known attitude: 30 degrees right bank must give zero error for its own quaternion and 30 for level
    sim_truth_t t = {0};
    const double a[3] = {30.0 * SIM_DEG, 0, 0};
    rot(a, t.r);
    const float q[4] = {cosf(0.2617994f), sinf(0.2617994f), 0.0f, 0.0f}, level[4] = {1.0f, 0.0f, 0.0f, 0.0f};
    const bool metric = tilt_error(&t, q) < 1e-4 && fabs(tilt_error(&t, level) - 30.0) < 1e-4;
    printf("tilt metric %s\n", metric ? "ok" : "FAILED");
    puts(ok && metric ? "SELF-TEST PASSED" : "SELF-TEST FAILED");
    return ok && metric ? 0 : 1;
}

// ---------- report ----------

typedef struct {
    double n, sum, max;
} avg_t;

static void avg_add(avg_t *a, double x)
{
    if (x >= 0.0) { // negative: not available in that run
        a->n++;
        a->sum += x;
        a->max = fmax(a->max, x);
    }
}

static double avg(const avg_t *a)
{
    return a->n > 0 ? a->sum / a->n : -1.0;
}

// Like snprintf, but a name that does not fit stops the program instead of reaching another file.
static void path_format(char *out, size_t cap, const char *format, ...)
{
    va_list args;
    va_start(args, format);
    const int n = vsnprintf(out, cap, format, args);
    va_end(args);
    if (n < 0 || (size_t)n >= cap) {
        abort();
    }
}

static const char *num(double x, int digits)
{
    static char s_buf[16][16];
    static int s_next;
    char *b = s_buf[s_next++ % 16];
    if (x < 0.0) {
        (void)snprintf(b, sizeof(s_buf[0]), "-");
    } else {
        (void)snprintf(b, sizeof(s_buf[0]), "%.*f", digits, x); // a value cut off here is absurd anyway
    }
    return b;
}

static void summary_line(const row_t *rows, int n, const char *label, const char *scenario, int gps, const char *engine)
{
    avg_t rms = {0}, p95 = {0}, sigma = {0}, dis = {0}, hz = {0}, av = {0}, good = {0}, bad = {0}, hv = {0}, hd = {0};
    double max = -1.0;
    for (int i = 0; i < n; i++) {
        const row_t *w = &rows[i];
        if (strcmp(w->engine, engine) != 0 || w->gps != gps || (scenario && strcmp(w->scenario, scenario) != 0)) {
            continue;
        }
        avg_add(&rms, w->tilt_rms < 0.0 ? -1.0 : w->tilt_rms * w->tilt_rms);
        avg_add(&p95, w->tilt_p95);
        avg_add(&sigma, w->sigma_mean);
        avg_add(&dis, w->dishonest);
        avg_add(&hz, w->hazard_s);
        avg_add(&av, w->avail);
        avg_add(w->mag_cal ? &good : &bad, w->head_p95);
        avg_add(&hv, w->head_valid);
        avg_add(&hd, w->head_dishonest);
        max = fmax(max, w->tilt_max);
    }
    if (av.n == 0) {
        return;
    }
    printf("%-10s %-3s %-9s|%6s %6s %6s |%6s %6s |%7s %7s |%6s |%6s %6s %6s %6s\n", label, gps ? "yes" : "no", engine,
           num(rms.n > 0 ? sqrt(avg(&rms)) : -1.0, 2), num(avg(&p95), 1), num(max, 1), num(avg(&sigma), 2),
           num(dis.n > 0 ? 100.0 * avg(&dis) : -1.0, 1), num(avg(&hz), 1), num(hz.max, 1), num(100.0 * avg(&av), 1),
           num(100.0 * avg(&hv), 0), num(avg(&good), 1), num(avg(&bad), 1),
           num(hd.n > 0 ? 100.0 * avg(&hd) : -1.0, 0));
}

static void drop_line(const row_t *rows, int n, const char *scenario, const char *engine)
{
    avg_t e[N_DROP] = {{0}}, nav = {0}, pos = {0}, dis = {0};
    int ok[N_DROP] = {0}, runs[N_DROP] = {0};
    for (int i = 0; i < n; i++) {
        const row_t *w = &rows[i];
        if (strcmp(w->engine, engine) != 0 || !w->gps || strcmp(w->scenario, scenario) != 0) {
            continue;
        }
        avg_add(&nav, w->nav_valid);
        avg_add(&pos, w->pos_rms);
        avg_add(&dis, w->pos_dishonest);
        for (int k = 0; k < N_DROP; k++) {
            if (w->drop_ok[k] >= 0) {
                avg_add(&e[k], w->drop_err[k]);
                runs[k]++;
                ok[k] += w->drop_ok[k];
            }
        }
    }
    if (nav.sum <= 0.0) {
        return; // this engine gives no position
    }
    printf("%-10s %-9s", scenario, engine);
    for (int k = 0; k < N_DROP; k++) {
        if (runs[k] == 0) {
            printf(" |%7s %7s %7s", "-", "-", "");
            continue;
        }
        printf(" |%7s %7s %3d/%-3d", num(avg(&e[k]), 1), num(e[k].n > 0 ? e[k].max : -1.0, 1), ok[k], runs[k]);
    }
    printf(" |%5s %7s %5s\n", num(100.0 * avg(&nav), 0), num(avg(&pos), 1),
           num(dis.n > 0 ? 100.0 * avg(&dis) : -1.0, 1));
}

static void report(const row_t *rows, int n)
{
    puts("                        |  tilt error, deg    | sigma  > 3 sg |  hazard, s     | shown |  heading");
    puts("scenario   GPS engine   |   rms    p95    max |  mean      %  |   mean    max  |    %  | "
         "valid% p95cal p95bad >3sg%");
    for (int s = 0; s < sim_scenario_count(); s++) {
        for (int gps = 1; gps >= 0; gps--) {
            for (int e = 0; e < N_ENGINES; e++) {
                summary_line(rows, n, sim_scenario_name(s), sim_scenario_name(s), gps, ENGINES[e]->name);
            }
        }
    }
    puts("");
    for (int gps = 1; gps >= 0; gps--) {
        for (int e = 0; e < N_ENGINES; e++) {
            summary_line(rows, n, "ALL", NULL, gps, ENGINES[e]->name);
        }
    }
    puts("\nHorizontal position with GPS     error in m at the end of a dropout: mean, max, runs still marked valid");
    puts("scenario   engine    |  10 s                |  30 s                |  60 s                | "
         "valid%  mean rms  >3sg%");
    for (int s = 0; s < sim_scenario_count(); s++) {
        for (int e = 0; e < N_ENGINES; e++) {
            drop_line(rows, n, sim_scenario_name(s), ENGINES[e]->name);
        }
    }
}

// ---------- command line ----------

static int usage(void)
{
    puts("judge [--quick] [--final] [--seeds N] [--jobs N] [--out DIR] [--engine NAME] "
         "[--scenario NAME] [--gps 0|1] [--seed N]\n"
         "judge --scenario NAME --engine NAME --seed N [--gps 0|1] --csv    time trace on standard output\n"
         "judge --scenario low_... --engine NAME --seed N [--gps 0|1] --phases    see phases.py\n"
         "judge --scenario low_... --engine NAME --seed N [--gps 0|1] --display   see display_heading.py\n"
         "judge --scenario low_... --engine NAME --seed N [--gps 0|1] --air       see air.py\n"
         "judge --selftest | --list");
    return 2;
}

int main(int argc, char **argv)
{
    bool quick = false, final = false, csv = false, phases = false, display = false, air = false;
    int seeds = 0, jobs = MAX_JOBS, gps_only = -1, only = -1, shard = -1;
    unsigned seed = 0;
    const char *engine = NULL, *scenario = NULL, *out = "sim/out";
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (strcmp(a, "--quick") == 0) {
            quick = true;
        } else if (strcmp(a, "--final") == 0) {
            final = true;
        } else if (strcmp(a, "--csv") == 0) {
            csv = true;
        } else if (strcmp(a, "--phases") == 0) {
            phases = true;
        } else if (strcmp(a, "--display") == 0) {
            display = true;
        } else if (strcmp(a, "--air") == 0) {
            air = true;
        } else if (strcmp(a, "--selftest") == 0) {
            return selftest();
        } else if (strcmp(a, "--list") == 0) {
            for (int s = 0; s < sim_scenario_count(); s++) {
                printf("%-10s %s\n", sim_scenario_name(s), sim_scenario_text(s));
            }
            return 0;
        } else if (!v) {
            return usage();
        } else {
            i++;
            if (strcmp(a, "--seeds") == 0) {
                seeds = atoi(v);
            } else if (strcmp(a, "--jobs") == 0) {
                jobs = atoi(v);
            } else if (strcmp(a, "--out") == 0) {
                out = v;
            } else if (strcmp(a, "--engine") == 0) {
                engine = v;
            } else if (strcmp(a, "--scenario") == 0) {
                scenario = v;
            } else if (strcmp(a, "--gps") == 0) {
                gps_only = atoi(v) != 0;
            } else if (strcmp(a, "--seed") == 0) {
                seed = (unsigned)strtoul(v, NULL, 10);
            } else if (strcmp(a, "--shard") == 0) { // internal: one of the parallel processes
                shard = atoi(v);
            } else {
                return usage();
            }
        }
    }
    bool found = !engine;
    for (int i = 0; i < N_ENGINES; i++) {
        found = found || engine_wanted(ENGINES[i], engine);
    }
    if (!found) {
        fprintf(stderr, "engine %s is not in this build\n", engine);
        return 2;
    }
    for (int s = 0; s < sim_scenario_count() && scenario; s++) {
        only = strcmp(scenario, sim_scenario_name(s)) == 0 ? s : only;
    }
    if (scenario && only < 0) {
        fprintf(stderr, "no scenario %s, see --list\n", scenario);
        return 2;
    }
    if (csv || phases || display || air) {
        if (only < 0 || !engine) {
            return usage();
        }
        const bool g = gps_only < 0 ? sim_scenario_uses_gps(only, true) : gps_only == 1;
        const case_t c = {only, g, seed ? seed : 1};
        if (phases) {
            run_phases(&c, engine);
        } else if (display) {
            run_display(&c, engine);
        } else if (air) {
            run_air(&c, engine);
        } else {
            run_case(&c, engine, NULL, true);
        }
        return 0;
    }

    static case_t cases[MAX_CASES];
    int n = 0;
    seeds = seeds > 0 ? seeds : quick ? 4 : 12;
    jobs = jobs < 1 ? 1 : jobs > MAX_JOBS ? MAX_JOBS : jobs;
    for (int s = 0; s < sim_scenario_count(); s++) { // the longest scenario comes first and spreads evenly
        if (only != s && strncmp(sim_scenario_name(s), "any_", 4) == 0) {
            continue; // half an hour each: phases.py runs them
        }
        const int ns = seed ? 1 : quick && s == 0 ? 1 : seeds;
        for (int k = 0; k < ns; k++) {
            for (int g = 1; g >= 0; g--) {
                if ((only < 0 || only == s) && (gps_only < 0 || gps_only == g) && sim_scenario_uses_gps(s, g == 1) &&
                    n < MAX_CASES) {
                    cases[n++] = (case_t){s, g == 1, seed ? seed : (final ? FINAL_SEEDS : 1) + (unsigned)k};
                }
            }
        }
    }

    char path[600] = {0};
    if (shard >= 0) {
        path_format(path, sizeof(path), "%s/part%d.csv", out, shard);
        FILE *f = fopen(path, "w");
        if (!f) {
            perror(path);
            return 1;
        }
        for (int i = shard; i < n; i += jobs) {
            run_case(&cases[i], engine, f, false);
        }
        return fclose(f) == 0 ? 0 : 1;
    }

    path_format(path, sizeof(path), "%s/results.csv", out);
    FILE *all = fopen(path, "w");
    if (!all) {
        perror(path);
        return 1;
    }
    fputs(HEADER, all);
    static row_t rows[MAX_CASES * N_ENGINES];
    int n_rows = 0, failed = 0;
#ifdef _WIN32
    intptr_t child[MAX_JOBS] = {0};
    char num_arg[MAX_JOBS][8] = {0};
    for (int j = 0; j < jobs; j++) {
        const char *args[64] = {argv[0]};
        int k = 1;
        for (int i = 1; i < argc && k < 60; i++) {
            args[k++] = argv[i];
        }
        path_format(num_arg[j], sizeof(num_arg[j]), "%d", j);
        args[k++] = "--shard";
        args[k++] = num_arg[j];
        child[j] = _spawnv(_P_NOWAIT, argv[0], args);
    }
    for (int j = 0; j < jobs; j++) {
        int status = 1;
        if (child[j] == -1 || _cwait(&status, child[j], 0) == -1 || status != 0) {
            fprintf(stderr, "ERROR: worker %d ended with code 0x%x; an engine may have crashed\n", j, (unsigned)status);
            failed = 1;
        }
    }
#else
    for (int j = 0; j < jobs; j++) { // one after the other; parallel only on Windows
        char part[600] = {0};
        path_format(part, sizeof(part), "%s/part%d.csv", out, j);
        FILE *f = fopen(part, "w");
        for (int i = j; f && i < n; i += jobs) {
            run_case(&cases[i], engine, f, false);
        }
        failed |= !f || fclose(f) != 0;
    }
#endif
    for (int j = 0; j < jobs; j++) {
        char line[1024] = {0};
        path_format(path, sizeof(path), "%s/part%d.csv", out, j);
        FILE *f = fopen(path, "r");
        while (f && fgets(line, sizeof(line), f)) {
            if (n_rows < MAX_CASES * N_ENGINES && read_row(line, &rows[n_rows])) {
                n_rows++;
                fputs(line, all);
            }
        }
        if (f) {
            fclose(f);
            remove(path);
        }
    }
    fclose(all);
    for (int i = 0; i < n; i++) {
        int have = 0; // one row for each engine
        for (int k = 0; k < n_rows; k++) {
            have += rows[k].seed == cases[i].seed && rows[k].gps == cases[i].gps &&
                   strcmp(rows[k].scenario, sim_scenario_name(cases[i].scenario)) == 0;
        }
        if (have != N_ENGINES) {
            failed = 1;
            printf("MISSING: %s seed %u gps %d\n", sim_scenario_name(cases[i].scenario), cases[i].seed, cases[i].gps);
        }
    }
    printf("%d runs, seeds from %u (%s)\n\n", n, seed ? seed : final ? FINAL_SEEDS : 1u,
           seed ? "chosen" : final ? "FINAL, not for tuning" : "development");
    report(rows, n_rows);
    return failed;
}

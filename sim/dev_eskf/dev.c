// SPDX-License-Identifier: GPL-3.0-or-later
// Development tests for engine_eskf*.c, which are included here to reach its internals.
//   dev jac                         Jacobians against finite differences, and covariance propagation
//   dev nees                        consistency over simulated flights: normalised squared errors
//   dev trace SCENARIO SEED GPS [STEP [FROM [TO]]]
//   dev extra                       cases the judge does not have: declination, GPS outliers, random garbage
//   dev gap                         a loss of data counts with its own length, whenever it comes
//   dev soak HOURS                  long run: covariance health
#include <stdio.h>
#include <stdlib.h>

#include "simflight.h"

#include "../../components/nav_core/engine_eskf.c"
#include "../../components/nav_core/engine_eskf_filter.c"
#include "../../components/nav_core/engine_eskf_align.c"
#include "../../components/nav_core/engine_eskf_gnss.c"
#include "../../components/nav_core/engine_eskf_mag.c"

static float rnd(void)
{
    return 2.0f * (float)rand() / (float)RAND_MAX - 1.0f;
}

static void random_state(eskf_t *s)
{
    init(s);
    eskf_set_attitude(s, rnd() * 1.0f, rnd() * 0.5f, rnd() * 3.0f);
    for (int i = 0; i < 3; i++) {
        s->v[i] = 40.0f * rnd();
        s->bg[i] = 0.02f * rnd();
        s->ba[i] = 0.2f * rnd();
        s->tc[i] = 1e-4f * rnd();
    }
    s->wind[0] = 8.0f * rnd();
    s->wind[1] = 8.0f * rnd();
    s->dtemp = 7.0f;
    s->pos_on = true;
}

static void perturb(eskf_t *s, int k, float d)
{
    s->dx[k] = d;
    eskf_inject(s);
}

// b minus a, as an error state
static void difference(const eskf_t *a, const eskf_t *b, float e[NX])
{
    const float qi[4] = {a->q[0], -a->q[1], -a->q[2], -a->q[3]};
    float dq[4] = {0};
    q_mul(b->q, qi, dq);
    for (int i = 0; i < 3; i++) {
        e[PHI + i] = 2.0f * dq[1 + i] * (dq[0] < 0.0f ? -1.0f : 1.0f);
        e[VEL + i] = b->v[i] - a->v[i];
        e[POS + i] = b->p[i] - a->p[i];
        e[BG + i] = b->bg[i] - a->bg[i];
        e[BA + i] = b->ba[i] - a->ba[i];
        e[TC + i] = b->tc[i] - a->tc[i];
    }
    e[WND] = b->wind[0] - a->wind[0];
    e[WND + 1] = b->wind[1] - a->wind[1];
    e[DEC] = b->dec - a->dec;
}

static int test_jacobians(void)
{
    static const float step[NX] = {.01f, .01f, .01f, 1, 1, 1, 1, 1, 1,
                                   .01f, .01f, .01f, .1f, .1f, .1f, 1, 1, .01f, 5e-4f, 5e-4f, 5e-4f};
    static eskf_t s, a, b;
    double worst_f = 0, worst_h = 0;
    for (int trial = 0; trial < 50; trial++) {
        random_state(&s);
        const float w[3] = {0.5f * rnd(), 0.5f * rnd(), 0.5f * rnd()};
        const float f[3] = {3.0f * rnd(), 3.0f * rnd(), -G0 + 3.0f * rnd()};
        for (int k = 0; k < NX; k++) {
            // One column of F: P = e e' for a unit error, so F P F' = (F e)(F e)'
            a = s;
            b = s;
            perturb(&b, k, step[k]);
            for (int i = 0; i < COV_DIV; i++) {
                propagate(&a, w, f, 0.0024f);
                propagate(&b, w, f, 0.0024f);
            }
            float e[NX] = {0};
            difference(&a, &b, e);
            memset(a.P, 0, sizeof(a.P));
            a.P[k][k] = 1e-6f; // small, so that no limit acts
            eskf_cov_predict(&a);
            for (int i = 0; i < 9; i++) {
                if (i == k) {
                    continue;
                }
                // Column k of F shows in P[i][k], because F[k][k] is 1
                const double err = fabs((double)(e[i] / step[k] - 1e6f * a.P[i][k]));
                worst_f = fmax(worst_f, err);
                if (err > 4e-2) {
                    printf("F[%d][%d]: numeric %g filter %g\n", i, k,
                           (double)(e[i] / step[k]), 1e6 * (double)a.P[i][k]);
                }
            }
        }
        for (int axis = 0; axis < 3; axis++) {
            float h[NX] = {0};
            const float u[3] = {s.v[0] - s.wind[0], s.v[1] - s.wind[1], s.v[2]};
            eskf_body_velocity_row(&s, axis, u, true, h);
            for (int k = 0; k < NX; k++) {
                float ub[2] = {0};
                for (int side = 0; side < 2; side++) {
                    b = s;
                    perturb(&b, k, (side ? 0.1f : -0.1f) * step[k]);
                    ub[side] = b.C[0][axis] * (b.v[0] - b.wind[0]) + b.C[1][axis] * (b.v[1] - b.wind[1]) +
                               b.C[2][axis] * b.v[2];
                }
                const double err = fabs((double)((ub[1] - ub[0]) / (0.2f * step[k]) - h[k]));
                worst_h = fmax(worst_h, err);
                if (err > 0.05) {
                    printf("H%d[%d]: error %g\n", axis, k, err);
                }
            }
        }
    }
    printf("Jacobians: largest error F %.2g, motion rule %.2g\n", worst_f, worst_h);
    return worst_f < 4e-2 && worst_h < 0.05 ? 0 : 1;
}

typedef struct {
    double tilt, vel, bias; // normalised squared errors: 2, 3 and 3 are expected
    double tilt_err, tilt_sig;
    double tilt_e[2], v_b[3], bias_e[3];
} check_t;

static double quad(const float P[NX][NX], const int *ix, const double *e, int n)
{
    double a[3][4] = {0};
    for (int i = 0; i < n; i++) {
        for (int j = 0; j < n; j++) {
            a[i][j] = (double)P[ix[i]][ix[j]];
        }
        a[i][n] = e[i];
    }
    for (int k = 0; k < n; k++) {
        for (int i = 0; i < n; i++) {
            if (i != k) {
                const double m = a[i][k] / a[k][k];
                for (int j = k; j <= n; j++) {
                    a[i][j] -= m * a[k][j];
                }
            }
        }
    }
    double r = 0;
    for (int i = 0; i < n; i++) {
        r += e[i] * a[i][n] / a[i][i];
    }
    return r;
}

static void check(const eskf_t *s, const sim_truth_t *t, const double bias[3], check_t *c)
{
    // phi of C_true = exp(phi) C_est, in the frame of the estimate. Its azimuth may be free, so take the
    // truth of "down" only: tilt error = d_est x d_true, seen in the estimated nav frame.
    double de[3] = {0};
    for (int i = 0; i < 3; i++) { // true down, body axes, turned by the estimate
        de[i] = (double)s->C[i][0] * t->r[2][0] + (double)s->C[i][1] * t->r[2][1] + (double)s->C[i][2] * t->r[2][2];
    }
    const double e[2] = {-de[1], de[0]}; // = -(z x de): phi turns de back onto z
    static const int it[2] = {PHI, PHI + 1}, ib[3] = {BG, BG + 1, BG + 2};
    static float P2[NX][NX];
    memcpy(P2, s->P, sizeof(P2));
    const float ax = sq(SENSOR_AXES);
    P2[0][0] += ax;
    P2[1][1] += ax;
    c->tilt = quad((const float (*)[NX])P2, it, e, 2);
    c->tilt_e[0] = e[0];
    c->tilt_e[1] = e[1];
    c->tilt_err = sqrt(e[0] * e[0] + e[1] * e[1]) / SIM_DEG;
    c->tilt_sig = (double)sqrtf(eskf_tilt_var(s)) / SIM_DEG;
    double eb[3] = {0};
    for (int i = 0; i < 3; i++) {
        eb[i] = bias[i] - (double)(s->bg[i] + s->tc[i] * s->dtemp);
        c->bias_e[i] = eb[i] / SIM_DEG;
        for (int j = 0; j < 3; j++) {
            P2[BG + i][BG + j] += s->dtemp * (s->P[BG + i][TC + j] + s->P[TC + i][BG + j]) +
                                 sq(s->dtemp) * s->P[TC + i][TC + j];
        }
        c->v_b[i] = 0;
        for (int j = 0; j < 3; j++) {
            const float u = s->v[j] - (j < 2 ? s->wind[j] : 0.0f);
            c->v_b[i] += (double)(s->C[j][i] * u);
        }
    }
    c->bias = quad((const float (*)[NX])P2, ib, eb, 3);
    if (s->yaw_gps) {
        static const int iv[3] = {VEL, VEL + 1, VEL + 2};
        const double ev[3] = {t->vel[0] - (double)s->v[0], t->vel[1] - (double)s->v[1], t->vel[2] - (double)s->v[2]};
        c->vel = quad(s->P, iv, ev, 3);
    } else {
        c->vel = -1;
    }
}

static void run(int sc, unsigned seed, bool gps, bool trace, double step, double t0, double t1, double sum[4])
{
    static eskf_t s;
    memset(&s, 0xA5, sizeof(s));
    init(&s);
    sim_t *sim = sim_open(sc, seed, gps);
    sim_sample_t m = {0};
    double bias[3] = {0}, next = t0;
    for (unsigned k = 0; sim_step(sim, &m); k++) {
        if (m.has_imu) {
            imu(&s, &m.imu);
        }
        if (m.has_mag) {
            eskf_mag(&s, &m.mag);
        }
        if (m.has_gnss) {
            eskf_gnss(&s, &m.gnss);
        }
        for (int i = 0; i < 3; i++) { // true bias, including scale error and all else that acts like one
            const double x = (double)m.imu.gyro[i] - m.truth.w[i];
            if (isfinite(x) && fabs(x) < 0.2) {
                bias[i] += (x - bias[i]) * fmax(0.0012, 1.0 / (k + 1.0));
            }
        }
        if (s.phase != PH_RUN || s.settling) {
            continue;
        }
        check_t c = {0};
        if (trace && m.t >= next && m.t < t1) {
            check(&s, &m.truth, bias, &c);
            next = m.t + step;
            printf("%6.1f bank %5.1f V %4.1f | tilt %5.2f sg %5.2f nees %6.1f | N %5.2f E %5.2f | ub %5.1f %5.1f %5.1f "
                   "sgv %4.1f %4.1f %4.1f"
                   " | be %6.3f %6.3f %6.3f sg %5.3f %5.3f nees %5.1f | ba %5.1f %5.1f %5.1f mg | rest %d gps %d\n",
                   m.t, m.truth.roll / SIM_DEG, m.truth.airspeed, c.tilt_err, c.tilt_sig, c.tilt, c.tilt_e[0] / SIM_DEG,
                   c.tilt_e[1] / SIM_DEG, c.v_b[0], c.v_b[1], c.v_b[2],
                   sqrt((double)s.P[3][3]), sqrt((double)s.P[4][4]),
                   sqrt((double)s.P[5][5]), c.bias_e[0], c.bias_e[1], c.bias_e[2], sqrt((double)s.P[BG][BG]) / SIM_DEG,
                   sqrt((double)s.P[BG + 1][BG + 1]) / SIM_DEG, c.bias,
                   (double)s.ba[0] / 0.00980665, (double)s.ba[1] / 0.00980665,
                   (double)s.ba[2] / 0.00980665, s.at_rest, s.yaw_gps);
        } else if (!trace && k % 100 == 0 && m.t > sim_info(sim)->t_eval) {
            check(&s, &m.truth, bias, &c);
            sum[0]++;
            sum[1] += c.tilt;
            sum[2] += c.bias;
            sum[3] += c.vel >= 0 ? c.vel : 3;
        }
    }
    sim_close(sim);
}

static int test_nees(void)
{
    puts("Mean normalised squared error (expected: tilt 2, gyro bias 3, velocity 3; higher = too confident)");
    puts("scenario    GPS: tilt   bias    vel   no GPS: tilt   bias");
    for (int sc = 0; sc < sim_scenario_count(); sc++) {
        printf("%-10s", sim_scenario_name(sc));
        for (int g = 1; g >= 0; g--) {
            double sum[4] = {0};
            const unsigned n = strcmp(sim_scenario_name(sc), "mixed") == 0 ? 2 : 8;
            for (unsigned seed = 1; seed <= n && sim_scenario_uses_gps(sc, g); seed++) {
                run(sc, seed, g, false, 0, 0, 0, sum);
            }
            if (sum[0] > 0) {
                printf(g ? "  %7.2f %6.2f %6.2f" : "   %8.2f %6.2f", sum[1] / sum[0], sum[2] / sum[0], sum[3] / sum[0]);
            } else {
                printf(g ? "        -      -      -" : "          -      -");
            }
        }
        putchar('\n');
    }
    return 0;
}

// Hours of flight in circles with noise, GPS coming and going: P must stay finite, symmetric and positive
static int test_soak(double hours)
{
    static eskf_t s;
    init(&s);
    const unsigned n = (unsigned)(hours * 3600.0 * 417.0);
    double psi = 0, pn = 0, pe = 0, worst = 0, bank = 0;
    const double V = 50;
    for (unsigned k = 0; k < n; k++) {
        const double t = k / 417.0;
        const bool fly = t > 20;
        const double V1 = fly ? fmin(V, (t - 20) * 2.0) : 0, want = t > 120 && fmod(t, 400) < 120 ? 0.25 : 0;
        const double ax = fly && V1 < V ? 2.0 : 0, roll = fmax(-0.1, fmin(0.1, want - bank));
        const double om = V1 > 1 ? 9.80665 * tan(bank) / V1 : 0;
        bank += roll / 417.0;
        psi += om / 417.0;
        const double vn = V1 * cos(psi), ve = V1 * sin(psi);
        pn += vn / 417.0;
        pe += ve / 417.0;
        ahrs_imu_t m = {.dt = 1.0f / 417.0f, .temp_c = 25.0f + 5.0f * (float)sin(t / 900.0)};
        const double w[3] = {roll, om * sin(bank), om * cos(bank)};
        const double f[3] = {ax / 9.80665, 0, -1.0 / cos(bank)};
        for (int i = 0; i < 3; i++) {
            m.gyro[i] = (float)w[i] + 0.01f + 0.0008f * rnd();
            m.acc[i] = (float)f[i] + 0.03f * rnd();
        }
        imu(&s, &m);
        if (k % 83 == 0 && fmod(t, 1500) < 900) {
            ahrs_gnss_t g = {.valid = true, .lat_deg = 59.0 + pn / 111400.0, .lon_deg = 15.0 + pe / 57400.0,
                             .alt_m = 500,
                             .vel_ned = {(float)vn + 0.05f * rnd(), (float)ve + 0.05f * rnd(), 0.05f * rnd()},
                             .pos_sigma_m = 1, .vel_sigma_mps = 0.05f, .age_s = 0};
            eskf_gnss(&s, &g);
        }
        if (k % 4170 == 0 && s.phase == PH_RUN) {
            const double e = fabs(atan2((double)s.C[2][1], (double)s.C[2][2]) - bank) / SIM_DEG;
            worst = fmax(worst, e);
            // Cholesky of P scaled to unit diagonal
            double L[NX][NX] = {{0}};
            for (int i = 0; i < NX; i++) {
                for (int j = 0; j <= i; j++) {
                    const double d = sqrt((double)s.P[i][i] * (double)s.P[j][j]);
                    double x = d > 0 ? (double)s.P[i][j] / d : i == j;
                    for (int q = 0; q < j; q++) {
                        x -= L[i][q] * L[j][q];
                    }
                    if (i == j) {
                        if (x < -1e-3 || !isfinite(x)) {
                            printf("P is not positive at t=%.0f, state %d: %g\n", t, i, x);
                            return 1;
                        }
                        L[i][i] = sqrt(fmax(x, 1e-9));
                    } else {
                        L[i][j] = x / L[j][j];
                    }
                }
            }
        }
    }
    printf("soak %.1f h: P stayed positive, worst roll error %.2f deg, tilt sigma %.2f deg, phase %d\n", hours, worst,
           (double)sqrtf(eskf_tilt_var(&s)) / SIM_DEG, s.phase);
    return 0;
}

// Judge flights with something added. Largest and 95 % errors after t_eval.
static void extra_run(const char *what, int sc, unsigned seed, double decl, int outlier, float size, double wind_change)
{
    static eskf_t s;
    init(&s);
    sim_t *sim = sim_open(sc, seed, true);
    sim_sample_t m = {0};
    double worst = 0, hworst = 0, hsum = 0, shown = 0, n = 0, bad = 0;
    unsigned g = 0;
    for (unsigned k = 0; sim_step(sim, &m); k++) {
        imu(&s, &m.imu);
        if (m.has_mag && decl != 0) { // turn the field about the vertical
            double f[3] = {0}, c[3] = {0};
            for (int i = 0; i < 3; i++) {
                f[i] = m.truth.r[i][0] * (double)m.mag.field[0] + m.truth.r[i][1] * (double)m.mag.field[1] +
                       m.truth.r[i][2] * (double)m.mag.field[2];
            }
            c[0] = cos(decl) * f[0] - sin(decl) * f[1];
            c[1] = sin(decl) * f[0] + cos(decl) * f[1];
            c[2] = f[2];
            for (int i = 0; i < 3; i++) {
                m.mag.field[i] = (float)(m.truth.r[0][i] * c[0] + m.truth.r[1][i] * c[1] + m.truth.r[2][i] * c[2]);
            }
        }
        if (m.has_mag) {
            eskf_mag(&s, &m.mag);
        }
        if (m.has_gnss) {
            const unsigned period = (unsigned)abs(outlier), len = outlier < 0 ? period / 10 : 1; // < 0: in a row
            if (outlier && ++g % period < len) {
                m.gnss.vel_ned[g / period % 3] += size;
                m.gnss.lat_deg += (double)size * 1e-4;
            }
            if (wind_change > 0) { // not the wind itself, but the same thing for the filter: velocity offset grows
                m.gnss.vel_ned[0] += (float)(wind_change * fmin(1.0, m.t / 300.0));
                m.gnss.lat_deg += wind_change * (m.t < 300 ? m.t * m.t / 600.0 : m.t - 150.0) / 111400.0;
            }
            eskf_gnss(&s, &m.gnss);
        }
        if (k % 40 == 0 && m.t > sim_info(sim)->t_eval) {
            ahrs_output_t o = {0};
            get(&s, &o);
            n++;
            if (o.mode == AHRS_ALIGN || o.mode == AHRS_FAIL) {
                continue;
            }
            shown++;
            double d = 0;
            float C[3][3] = {0};
            q_to_c(o.q, C);
            for (int i = 0; i < 3; i++) {
                d += (double)C[2][i] * m.truth.r[2][i];
            }
            const double e = acos(fmin(1, d)) / SIM_DEG;
            worst = fmax(worst, e);
            bad += e > 3 * (double)o.tilt_sigma_deg;
            if (o.heading_valid) {
                const double h =
                    fabs(remainder(atan2((double)C[1][0], (double)C[0][0]) - m.truth.yaw, 2 * SIM_PI)) / SIM_DEG;
                hworst = fmax(hworst, h);
                hsum += h;
            }
        }
    }
    sim_close(sim);
    printf("%-26s %-9s seed %u: tilt max %5.2f, >3 sigma %4.1f %%, heading mean %5.1f max %5.1f, shown %3.0f %%\n",
           what, sim_scenario_name(sc), seed, worst, 100 * bad / fmax(1, shown),
           hsum / fmax(1, shown), hworst, 100 * shown / n);
}

static float garbage(void)
{
    static const float X[] = {NAN, INFINITY, -INFINITY, 0.0f, -0.0f, 1e30f, -1e30f, 1e-40f, 1.0f, -1.0f, 500.0f};
    return rand() % 3 ? rnd() * (rand() % 2 ? 1.0f : 1e4f) : X[rand() % 11];
}

// Mostly good data with garbage bursts: outputs must stay finite, and good data must bring it back
static int test_garbage(void)
{
    static eskf_t s;
    init(&s);
    unsigned fails = 0, back = 0;
    for (unsigned k = 0; k < 3000000; k++) {
        const bool burst = k % 30000 > 20000 && k % 30000 < 21000;
        ahrs_imu_t m = {1.0f / 417.0f, {0.01f + 1e-3f * rnd(), 1e-3f * rnd(), 1e-3f * rnd()},
                         {1e-3f * rnd(), 1e-3f * rnd(), -1.0f + 1e-3f * rnd()}, 20.0f, false};
        ahrs_mag_t b = {{0.16f + 3e-3f * rnd(), 3e-3f * rnd(), 0.48f + 3e-3f * rnd()}};
        ahrs_gnss_t g = {true, 59.0, 15.0, 100.0f + rnd(),
                         {0.05f * rnd(), 0.05f * rnd(), 0.05f * rnd()}, 1.0f, 0.06f, 0.1f};
        if (burst) {
            float *f = rand() % 2 ? &m.dt : &m.gyro[0];
            *f = garbage();
            m.acc[rand() % 3] = garbage();
            m.temp_c = garbage();
            b.field[rand() % 3] = garbage();
            g.vel_ned[rand() % 3] = garbage();
            g.age_s = garbage();
            g.pos_sigma_m = garbage();
            g.lat_deg = (double)garbage();
        }
        imu(&s, &m);
        if (k % 5 == 0) {
            eskf_mag(&s, &b);
        }
        if (k % 83 == 0) {
            eskf_gnss(&s, &g);
        }
        ahrs_output_t o = {0};
        get(&s, &o);
        const float q2 = o.q[0] * o.q[0] + o.q[1] * o.q[1] + o.q[2] * o.q[2] + o.q[3] * o.q[3];
        if (!(q2 > 0.99f && q2 < 1.01f) || !isfinite(o.tilt_sigma_deg) || !isfinite(o.pos_sigma_m) ||
            !isfinite(o.lat_deg) || !finite3(o.vel_ned)) {
            printf("garbage: bad output at sample %u\n", k);
            return 1;
        }
        if (k % 30000 == 29999) {
            const bool good = o.mode == AHRS_INS && fabsf(s.C[2][2]) > 0.999f;
            back += good;
            fails += !good;
        }
    }
    printf("garbage: outputs stayed finite, recovered from %u of %u bursts\n", back, back + fails);
    return fails > 0;
}

static int test_extra(void)
{
    for (int sc = 0; sc < sim_scenario_count(); sc++) {
        const char *n = sim_scenario_name(sc);
        if (strcmp(n, "turn") != 0 && strcmp(n, "climb") != 0 && strcmp(n, "turb") != 0 &&
            strcmp(n, "drop_turn") != 0) {
            continue;
        }
        for (unsigned seed = 1; seed <= 4; seed++) {
            extra_run("declination +15", sc, seed, 15 * SIM_DEG, 0, 0, 0);
            extra_run("30 m/s outlier, 1 in 5", sc, seed, 0, 5, 30, 0);
            extra_run("5 m/s outlier, 1 in 5", sc, seed, 0, 5, 5, 0);
            extra_run("30 m/s pair, 2 in 20", sc, seed, 0, -20, 30, 0);
            extra_run("5 m/s pair, 2 in 20", sc, seed, 0, -20, 5, 0);
            extra_run("30 m/s row, 10 in 100", sc, seed, 0, -100, 30, 0);
            extra_run("5 m/s row, 10 in 100", sc, seed, 0, -100, 5, 0);
            extra_run("30 m/s row, 20 in 200", sc, seed, 0, -200, 30, 0);
            extra_run("5 m/s row, 20 in 200", sc, seed, 0, -200, 5, 0);
            extra_run("30 m/s row, 40 in 400", sc, seed, 0, -400, 30, 0);
            extra_run("5 m/s row, 40 in 400", sc, seed, 0, -400, 5, 0);
            extra_run("wind change 20 m/s", sc, seed, 0, 0, 0, 20);
        }
    }
    return test_garbage();
}

static void rest(eskf_t *s, float dt)
{
    const ahrs_imu_t m = {dt, {1e-3f * rnd(), 1e-3f * rnd(), 1e-3f * rnd()},
                          {3e-3f * rnd(), 3e-3f * rnd(), -1.0f + 3e-3f * rnd()}, 25.0f, true};
    imu(s, &m);
}

static int test_gap(void)
{
    static eskf_t s_s;
    const float dt = 1.0f / 417.0f, gap = 0.5f;
    int failed = 0;
    for (uint32_t phase = 0; phase < RULE_DIV; phase++) {
        init(&s_s);
        for (int i = 0; i < 417 * 5; i++) {
            rest(&s_s, dt);
        }
        s_s.settling = s_s.settle_free = true; // as after a fault
        s_s.settle_t = s_s.rule_t = 0.0f;
        while (s_s.tick % RULE_DIV != phase) {
            rest(&s_s, dt);
        }
        const float before = s_s.settle_t + s_s.rule_t;
        rest(&s_s, gap);
        for (uint32_t i = 0; i < RULE_DIV; i++) {
            rest(&s_s, dt);
        }
        const float counted = s_s.settle_t + s_s.rule_t - before;
        failed += fabsf(counted - gap - (float)RULE_DIV * dt) > 0.01f;
    }
    printf("gap: wrong length in %d of %d phases\n", failed, RULE_DIV);
    return failed > 0;
}

int main(int argc, char **argv)
{
    const char *cmd = argc > 1 ? argv[1] : "jac";
    if (strcmp(cmd, "nees") == 0) {
        return test_nees();
    }
    if (strcmp(cmd, "extra") == 0) {
        return test_extra();
    }
    if (strcmp(cmd, "gap") == 0) {
        return test_gap();
    }
    if (strcmp(cmd, "soak") == 0) {
        return test_soak(argc > 2 ? atof(argv[2]) : 1.0);
    }
    if (strcmp(cmd, "trace") == 0 && argc >= 5) {
        for (int sc = 0; sc < sim_scenario_count(); sc++) {
            if (strcmp(sim_scenario_name(sc), argv[2]) == 0) {
                run(sc, (unsigned)atoi(argv[3]), atoi(argv[4]), true,
                    argc > 5 ? atof(argv[5]) : 10, argc > 6 ? atof(argv[6]) : 0,
                    argc > 7 ? atof(argv[7]) : 1e9, NULL);
            }
        }
        return 0;
    }
    return test_jacobians();
}

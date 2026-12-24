// SPDX-License-Identifier: GPL-3.0-or-later
// Ideal filter: how well could any causal filter do on the simulated flights?
//
// A Kalman filter linearised about the truth, with the simulator's own error model and statistics. For a
// linear system with Gaussian noise its covariance is the posterior Cramer-Rao bound for filtering. It is not
// an engine: it reads the simulator's inner state, so it runs in this program and not in the judge. The filter
// also runs on the actual sensor errors, which shows whether the covariance is honest.
//
//   ideal --scenario NAME --seed N --gps 0|1 --model 0|1|2      one line of CSV
//
// model 0: IMU, compass, GPS, and "standing still" is known when it is true
// model 1: + rolling on wheels is known, wind is steady (4.9 m/s per axis), airspeed 50 m/s +-8 (60 s),
//            angle of attack 3 deg +-2 (20 s), sideslip with the simulator's statistics, slips announced
// model 2: as 1, but the simulator's formula for angle of attack from airspeed and bank is known to 0.2 deg
#include <stdio.h>

#include "../simflight.c"

enum { PHI, VEL = 3, POS = 6, GB = 9, GM = 12, GS = 21, GT = 24, AB = 27, AM = 30, VRE = 39, AT = 42, HARD = 45,
       SOFT = 48, EP = 57, EV = 60, LEV = 63, WIND = 66, V = 68, AL, BE, DV, N = 74 };
#define MAX_ERR 400000
#define TRUNC 0.88 // standard deviation left after typ() cuts the tails at 2 sigma

static double s_p[N][N], s_x[N], s_xt[N]; // covariance, estimate, truth; attitude, velocity and position are errors
static int s_model;

typedef struct {
    int n, i[40];
    double h[40];
} row_t;

static void add(row_t *r, int i, double h)
{
    r->i[r->n] = i;
    r->h[r->n++] = h;
}

// noise: the part of the measurement that no state explains
static void update(const row_t *r, double noise, double sigma)
{
    double ph[N] = {0}, s = sigma * sigma, innov = noise;
    for (int k = 0; k < N; k++) {
        ph[k] = 0.0;
        for (int j = 0; j < r->n; j++) {
            ph[k] += s_p[k][r->i[j]] * r->h[j];
        }
    }
    for (int j = 0; j < r->n; j++) {
        s += ph[r->i[j]] * r->h[j];
        innov -= r->h[j] * (s_x[r->i[j]] - s_xt[r->i[j]]);
    }
    for (int k = 0; k < N; k++) {
        s_x[k] += ph[k] / s * innov;
        const double g = ph[k] / s;
        for (int j = 0; j < N; j++) {
            s_p[k][j] -= g * ph[j];
        }
    }
}

static void prior(int i, double mean, double sigma)
{
    for (int k = 0; k < N; k++) {
        s_p[i][k] = s_p[k][i] = 0.0;
    }
    s_p[i][i] = sigma * sigma;
    s_x[i] = mean;
}

static void ou(int i, double sigma, double tau, double dt)
{
    const double a = exp(-dt / tau);
    for (int k = 0; k < N; k++) {
        s_p[i][k] *= a;
        s_p[k][i] *= a;
    }
    s_p[i][i] += sigma * sigma * (1.0 - a * a);
    s_x[i] *= a;
}

// m = [a x] : m * b = a x b
static void cross(const double a[3], double m[3][3])
{
    const double c[3][3] = {{0, -a[2], a[1]}, {a[2], 0, -a[0]}, {-a[1], a[0], 0}};
    memcpy(m, c, sizeof(c));
}

static double rise_of(const sim_t *s, double t) { return s->warm * (1.0 - exp(-t / s->warm_tau)); }

static void read_truth(const sim_t *s)
{
    memset(s_xt, 0, sizeof(s_xt));
    for (int i = 0; i < 3; i++) {
        s_xt[GB + i] = s->gb[i];
        s_xt[GS + i] = s->gsens[i];
        s_xt[GT + i] = s->gtc[i];
        s_xt[AB + i] = s->ab[i];
        s_xt[VRE + i] = s->vre[i];
        s_xt[AT + i] = s->atc[i];
        s_xt[HARD + i] = s->hard[i];
        s_xt[EP + i] = s->gnss_err[i];
        s_xt[EV + i] = s->gnss_verr[i];
        s_xt[LEV + i] = s->lever[i];
        s_xt[DV + i] = s->dv[i].x;
        for (int j = 0; j < 3; j++) {
            s_xt[GM + 3 * i + j] = s->gmat[i][j] - (i == j);
            s_xt[AM + 3 * i + j] = s->amat[i][j] - (i == j);
            s_xt[SOFT + 3 * i + j] = s->soft[i][j] - (i == j);
        }
    }
    s_xt[WIND] = s->wind[0];
    s_xt[WIND + 1] = s->wind[1];
    s_xt[V] = s->v.x - 50.0;
    s_xt[AL] = s->alpha.x - (s_model == 2 ? target_alpha(s) : 3.0 * SIM_DEG);
    s_xt[BE] = s->beta.x;
}

// Sensor errors as rows: gyro (rad/s) and accelerometer (g) error per unit of each parameter, axis i
static void gyro_row(row_t *r, int i, const double w[3], const double f[3], double rise)
{
    r->n = 0;
    add(r, GB + i, 1.0);
    add(r, GS + i, f[i]);
    add(r, GT + i, rise);
    for (int j = 0; j < 3; j++) {
        add(r, GM + 3 * i + j, w[j]);
    }
}
static void acc_row(row_t *r, int i, const double f[3], double rise, double pw)
{
    r->n = 0;
    add(r, AB + i, 1.0);
    add(r, VRE + i, pw * pw);
    add(r, AT + i, rise);
    for (int j = 0; j < 3; j++) {
        add(r, AM + 3 * i + j, f[j]);
    }
}
static double dot_err(const row_t *r)
{
    double e = 0.0;
    for (int j = 0; j < r->n; j++) {
        e += r->h[j] * (s_x[r->i[j]] - s_xt[r->i[j]]);
    }
    return e;
}

// Covariance over dt with the mean attitude, rates and specific force of the interval
static void propagate(const sim_t *s, double t, double dt, const double R[3][3], const double w[3], const double f[3])
{
    static double D[9][N], E[9][9];
    row_t g[3] = {0}, a[3] = {0};
    double an[3] = {0}, X[3][3] = {0};
    for (int i = 0; i < 3; i++) {
        gyro_row(&g[i], i, w, f, rise_of(s, t));
        acc_row(&a[i], i, f, rise_of(s, t), s->power);
        an[i] = SIM_G * (R[i][0] * f[0] + R[i][1] * f[1] + R[i][2] * f[2]);
    }
    cross(an, X);
    // D = (F dt) P for the nine navigation rows
    static double gp[3][N], ap[3][N];
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < N; k++) {
            gp[i][k] = ap[i][k] = 0.0;
            for (int j = 0; j < g[i].n; j++) {
                gp[i][k] += g[i].h[j] * s_p[g[i].i[j]][k];
            }
            for (int j = 0; j < a[i].n; j++) {
                ap[i][k] += a[i].h[j] * s_p[a[i].i[j]][k];
            }
        }
    }
    for (int i = 0; i < 3; i++) {
        for (int k = 0; k < N; k++) {
            D[i][k] = D[3 + i][k] = 0.0;
            for (int j = 0; j < 3; j++) {
                D[i][k] -= dt * R[i][j] * gp[j][k];
                D[3 + i][k] -= dt * (X[i][j] * s_p[PHI + j][k] + SIM_G * R[i][j] * ap[j][k]);
            }
            D[6 + i][k] = dt * s_p[VEL + i][k];
        }
    }
    // E = D (F dt)'
    for (int m = 0; m < 9; m++) {
        double gd[3] = {0}, ad[3] = {0};
        for (int i = 0; i < 3; i++) {
            for (int j = 0; j < g[i].n; j++) {
                gd[i] += D[m][g[i].i[j]] * g[i].h[j];
            }
            for (int j = 0; j < a[i].n; j++) {
                ad[i] += D[m][a[i].i[j]] * a[i].h[j];
            }
        }
        for (int i = 0; i < 3; i++) {
            E[m][i] = E[m][3 + i] = 0.0;
            for (int j = 0; j < 3; j++) {
                E[m][i] -= dt * R[i][j] * gd[j];
                E[m][3 + i] -= dt * (X[i][j] * D[m][PHI + j] + SIM_G * R[i][j] * ad[j]);
            }
            E[m][6 + i] = dt * D[m][VEL + i];
        }
    }
    for (int m = 0; m < 9; m++) {
        for (int k = 0; k < N; k++) {
            s_p[m][k] += D[m][k];
            s_p[k][m] += D[m][k];
        }
    }
    for (int m = 0; m < 9; m++) {
        for (int k = 0; k < 9; k++) {
            s_p[m][k] += 0.5 * (E[m][k] + E[k][m]);
        }
    }
    const double gn = 3.8e-3 * SIM_DEG * sqrt(0.5 * SIM_RATE_HZ), an1 = 75e-6 * sqrt(0.5 * SIM_RATE_HZ);
    const double gq = 0.0175 * SIM_DEG, aq = 0.000244;
    for (int i = 0; i < 3; i++) {
        s_p[PHI + i][PHI + i] += (gn * gn + gq * gq / 12.0) * DT * dt;
        s_p[VEL + i][VEL + i] += (an1 * an1 + aq * aq / 12.0) * SIM_G * SIM_G * DT * dt;
        s_p[GB + i][GB + i] += 1e-6 * SIM_DEG * SIM_DEG * dt;
        s_p[AB + i][AB + i] += 25e-12 * dt;
    }
    // air
    const seg_t *c = &s->seg[s->iseg];
    const double tb = s->v.x > 36.0 ? c->turb : 0.0;
    const bool slip = fabs(s->beta.x) > 3.0 * SIM_DEG * (1.0 + 2.0 * tb) || c->beta != 0.0;
    const double sd = 0.01 + 0.12 * c->hand, td = c->hand > 0.0 ? 0.3 : 1.5;
    ou(V, 8.0, 60.0, dt);
    ou(AL, s_model == 2 ? (0.2 + tb) * SIM_DEG : 2.0 * SIM_DEG, s_model == 2 ? 1.5 : 20.0, dt);
    ou(BE, (0.3 + 2.0 * tb + (slip ? 10.0 : 0.0)) * SIM_DEG, 1.5, dt);
    ou(DV, sd + 0.35 * tb, td, dt);
    ou(DV + 1, sd + 0.35 * tb, td, dt);
    ou(DV + 2, sd + 1.2 * tb, td, dt);
}

// What is known about the motion without any sensor
static void motion(const sim_t *s, bool hand)
{
    static bool was_air;
    const seg_t *c = &s->seg[s->iseg];
    const double (*R)[3] = s->tr.r;
    const bool air = !hand && (s->v.x > 30.0 && (s->airborne.x > 1e-4 || fabs(s->gamma.x) > 1e-5));
    if (air && !was_air) {
        prior(V, 0.0, 8.0);
        prior(AL, 0.0, (s_model == 2 ? 3.0 : 2.0) * SIM_DEG); // rotation from the ground attitude
        prior(BE, 0.0, 0.5 * SIM_DEG);
    }
    was_air = air;
    const double speed = sqrt(s->tr.vel[0] * s->tr.vel[0] + s->tr.vel[1] * s->tr.vel[1] + s->tr.vel[2] * s->tr.vel[2]);
    if (!air && s->v.x < 0.003 && speed < 0.003 && c->hand == 0.0) {
        for (int i = 0; i < 3; i++) {
            row_t r = {0};
            add(&r, VEL + i, 1.0);
            update(&r, s->tr.vel[i], 0.003);
        }
        return;
    }
    if (s_model == 0) {
        return;
    }
    if (hand) {
        for (int i = 0; i < 3; i++) {
            row_t r = {0};
            add(&r, VEL + i, 1.0);
            add(&r, DV + i, -1.0);
            update(&r, 0.0, 0.01);
        }
        return;
    }
    double va[3] = {0}, X[3][3] = {0};
    for (int i = 0; i < 3; i++) {
        va[i] = s->tr.vel[i] - s->dv[i].x - s->wind[i] * s->airborne.x;
    }
    cross(va, X);
    if (!air) { // on wheels: no sideways and no vertical speed
        row_t r = {0}, d = {0};
        add(&d, VEL + 2, 1.0);
        update(&d, 0.0, 0.02);
        for (int j = 0; j < 3; j++) {
            add(&r, VEL + j, R[j][1]);
            add(&r, PHI + j, R[0][1] * X[0][j] + R[1][1] * X[1][j] + R[2][1] * X[2][j]);
        }
        update(&r, 0.0, 0.05);
        return;
    }
    const double ca = cos(s->alpha.x), sa = sin(s->alpha.x), cb = cos(s->beta.x), sb = sin(s->beta.x), v = s->v.x;
    const double d[3] = {cb * ca, sb, cb * sa}, db[3] = {-sb * ca, cb, -sb * sa}, da[3] = {-cb * sa, 0.0, cb * ca};
    const double dadv = s_model == 2 ? -2.0 * target_alpha(s) / v : 0.0;
    for (int i = 0; i < 3; i++) {
        row_t r = {0};
        for (int j = 0; j < 3; j++) {
            add(&r, PHI + j, R[0][i] * X[0][j] + R[1][i] * X[1][j] + R[2][i] * X[2][j]);
            add(&r, VEL + j, R[j][i]);
            add(&r, DV + j, -R[j][i]);
        }
        add(&r, WIND, -s->airborne.x * R[0][i]);
        add(&r, WIND + 1, -s->airborne.x * R[1][i]);
        add(&r, V, -d[i] - v * da[i] * dadv);
        add(&r, BE, -v * db[i]);
        add(&r, AL, -v * da[i]);
        update(&r, 0.0, 0.05);
    }
}

static int by_value(const void *a, const void *b)
{
    const double d = *(const double *)a - *(const double *)b;
    return (d > 0) - (d < 0);
}

int main(int argc, char **argv)
{
    int scenario = -1, gps = 1;
    unsigned seed = 1;
    for (int i = 1; i + 1 < argc; i += 2) {
        if (!strcmp(argv[i], "--scenario")) {
            for (int k = 0; k < sim_scenario_count(); k++) {
                if (!strcmp(argv[i + 1], sim_scenario_name(k))) {
                    scenario = k;
                }
            }
        } else if (!strcmp(argv[i], "--seed")) {
            seed = (unsigned)atoi(argv[i + 1]);
        } else if (!strcmp(argv[i], "--gps")) {
            gps = atoi(argv[i + 1]);
        } else if (!strcmp(argv[i], "--model")) {
            s_model = atoi(argv[i + 1]);
        }
    }
    if (scenario < 0 || strncmp(sim_scenario_name(scenario), "bad_", 4) == 0 || !sim_scenario_uses_gps(scenario, gps)) {
        fputs("ideal: unknown scenario, or one that does not apply\n", stderr);
        return 2;
    }
    sim_t *s = sim_open(scenario, seed, gps);
    const bool hand = !strcmp(sim_scenario_name(scenario), "hand"), airstart = s->v.x > 30.0;
    double total = 0.0;
    for (int i = 0; i < 9; i++) {
        total += 0.5 * s->vib_a[i / 3][i % 3] * s->vib_a[i / 3][i % 3];
    }
    const bool ac = s->info.acc_calibrated, mc = s->info.mag_calibrated;
    rng_t r0 = {0};
    rng_init(&r0, 7, seed, 77);
    for (int i = 0; i < 3; i++) {
        const double tilt = hand || airstart ? 60.0 : 5.0, vs = airstart ? 35.0 : 0.05;
        const double sp = i == 2 ? 100.0 * SIM_DEG : tilt * SIM_DEG;
        prior(PHI + i, sp * typ(&r0, 1.0), sp);
        prior(VEL + i, vs * typ(&r0, 1.0), vs);
        prior(POS + i, 0.0, 3000.0);
        prior(GB + i, 0.0, TRUNC * SIM_DEG);
        prior(GS + i, 0.0, TRUNC * 0.05 * SIM_DEG);
        prior(GT + i, 0.0, TRUNC * 0.010 * SIM_DEG);
        prior(AB + i, 0.0, TRUNC * (ac ? 0.003 : 0.020));
        prior(VRE + i, 0.0, TRUNC * 0.02 * total);
        prior(AT + i, 0.0, TRUNC * 1e-4);
        prior(HARD + i, 0.0, (mc ? 0.006 : 0.4) / sqrt(3.0));
        prior(EP + i, 0.0, i < 2 ? 0.55 : 1.2);
        prior(EV + i, 0.0, i < 2 ? 0.03 : 0.05);
        prior(LEV + i, 0.0, 0.7 / sqrt(3.0));
        prior(DV + i, 0.0, 0.05);
        for (int j = 0; j < 3; j++) {
            prior(GM + 3 * i + j, 0.0, TRUNC * (i == j ? 0.01 : 0.5 * SIM_DEG));
            prior(AM + 3 * i + j, 0.0, TRUNC * (i == j ? (ac ? 0.002 : 0.01) : 0.5 * SIM_DEG));
            prior(SOFT + 3 * i + j, 0.0, TRUNC * (mc ? 0.01 : i == j ? 0.08 : 0.05));
        }
    }
    prior(WIND, 0.0, 12.0 / sqrt(6.0));
    prior(WIND + 1, 0.0, 12.0 / sqrt(6.0));
    prior(V, 0.0, 8.0);
    prior(AL, 0.0, 2.0 * SIM_DEG);
    prior(BE, 0.0, 0.5 * SIM_DEG);

    sim_sample_t o = {0};
    double Rm[3][3] = {{0}}, wm[3] = {0}, fm[3] = {0}, t = 0.0;
    int m = 0, tick = 0, n = 0, ndrop = 0;
    double *err = malloc(sizeof(double) * MAX_ERR), se = 0.0, sp = 0.0;
    double drop_err[SIM_MAX_DROPS] = {0}, drop_sig[SIM_MAX_DROPS] = {0};
    if (!err) {
        abort();
    }
    struct { sim_truth_t tr; double t; } snap[2] = {0};
    double fix = s->next_fix;
    for (int k = 0;; k++) {
        double R0[3][3] = {0};
        memcpy(R0, s->tr.r, sizeof(R0));
        if (!sim_step(s, &o)) {
            break;
        }
        t = o.t;
        read_truth(s);
        // error of the estimate over this sample, from the actual sensor values
        const double rise = rise_of(s, t);
        double dw[3] = {0}, df[3] = {0}, an[3] = {0}, X[3][3] = {0}, dv[3] = {0};
        for (int i = 0; i < 3; i++) {
            row_t g = {0}, a = {0};
            gyro_row(&g, i, o.truth.w, o.truth.f, rise);
            acc_row(&a, i, o.truth.f, rise, s->power);
            double tw = o.truth.w[i], tf = o.truth.f[i]; // what the sensor would read without noise
            for (int j = 0; j < g.n; j++) {
                tw += g.h[j] * s_xt[g.i[j]];
            }
            for (int j = 0; j < a.n; j++) {
                tf += a.h[j] * s_xt[a.i[j]];
            }
            dw[i] = (double)o.imu.gyro[i] - tw - dot_err(&g);
            df[i] = (double)o.imu.acc[i] - tf - dot_err(&a);
        }
        for (int i = 0; i < 3; i++) {
            an[i] = 0.0;
            for (int j = 0; j < 3; j++) {
                const double r = 0.5 * (R0[i][j] + o.truth.r[i][j]);
                an[i] += SIM_G * r * o.truth.f[j];
                Rm[i][j] += r;
            }
            wm[i] += o.truth.w[i];
            fm[i] += o.truth.f[i];
        }
        cross(an, X);
        for (int i = 0; i < 3; i++) {
            dv[i] = 0.0;
            for (int j = 0; j < 3; j++) {
                dv[i] += -X[i][j] * s_x[PHI + j] + SIM_G * o.truth.r[i][j] * df[j];
            }
        }
        for (int i = 0; i < 3; i++) {
            s_x[POS + i] += DT * s_x[VEL + i];
            s_x[VEL + i] += DT * dv[i];
            for (int j = 0; j < 3; j++) {
                s_x[PHI + i] += DT * o.truth.r[i][j] * dw[j];
            }
        }
        m++;
        if (s->next_fix != fix) {
            fix = s->next_fix;
            snap[0] = snap[1];
            snap[1].tr = o.truth;
            snap[1].t = t;
        }
        if (m == 4 || o.has_mag || o.has_gnss) {
            for (int i = 0; i < 3; i++) {
                wm[i] /= m;
                fm[i] /= m;
                for (int j = 0; j < 3; j++) {
                    Rm[i][j] /= m;
                }
            }
            propagate(s, t, m * DT, Rm, wm, fm);
            memset(Rm, 0, sizeof(Rm));
            memset(wm, 0, sizeof(wm));
            memset(fm, 0, sizeof(fm));
            m = 0;
        }
        if (o.has_mag) {
            double b[3] = {0}, Xe[3][3] = {0};
            cross(s->earth, Xe);
            for (int i = 0; i < 3; i++) {
                b[i] = o.truth.r[0][i] * s->earth[0] + o.truth.r[1][i] * s->earth[1] + o.truth.r[2][i] * s->earth[2];
            }
            for (int i = 0; i < 3; i++) {
                row_t r = {0};
                double z = (double)o.mag.field[i] - b[i] - s_xt[HARD + i];
                add(&r, HARD + i, 1.0);
                for (int j = 0; j < 3; j++) {
                    add(&r, SOFT + 3 * i + j, b[j]);
                    add(&r, PHI + j,
                        o.truth.r[0][i] * Xe[0][j] + o.truth.r[1][i] * Xe[1][j] + o.truth.r[2][i] * Xe[2][j]);
                    z -= s_xt[SOFT + 3 * i + j] * b[j];
                }
                update(&r, z, 0.0035);
            }
        }
        if (o.has_gnss && o.gnss.valid) {
            const double age = (double)o.gnss.age_s;
            const int q = fabs(snap[0].t + age - t) < fabs(snap[1].t + age - t) ? 0 : 1;
            const sim_truth_t *u = &snap[q].tr;
            const double a = t - snap[q].t, *w = u->w;
            const double mp[3] = {(o.gnss.lat_deg * SIM_DEG - u->lat) * 6371000.0,
                                  (o.gnss.lon_deg * SIM_DEG - u->lon) * 6371000.0 * cos(u->lat),
                                  u->alt - (double)o.gnss.alt_m};
            double W[3][3] = {0};
            cross(w, W);
            for (int i = 0; i < 3; i++) {
                ou(EP + i, i < 2 ? 0.55 : 1.2, 60.0, 0.2);
                ou(EV + i, i < 2 ? 0.03 : 0.05, 1.0, 0.2);
            }
            for (int i = 0; i < 3; i++) {
                row_t r = {0}, v = {0};
                double zp = mp[i] - s_xt[EP + i], zv = (double)o.gnss.vel_ned[i] - u->vel[i] - s_xt[EV + i];
                add(&r, POS + i, 1.0);
                add(&r, VEL + i, -a);
                add(&r, EP + i, 1.0);
                add(&v, VEL + i, 1.0);
                add(&v, EV + i, 1.0);
                for (int j = 0; j < 3; j++) {
                    const double rw = u->r[i][0] * W[0][j] + u->r[i][1] * W[1][j] + u->r[i][2] * W[2][j];
                    add(&r, LEV + j, u->r[i][j]);
                    add(&v, LEV + j, rw);
                    add(&v, PHI + j, a * X[i][j]); // back to the time of the fix
                    add(&v, AB + j, a * SIM_G * o.truth.r[i][j]);
                    add(&r, PHI + j, -0.5 * a * a * X[i][j]);
                    zp -= u->r[i][j] * s_xt[LEV + j];
                    zv -= rw * s_xt[LEV + j];
                }
                update(&r, zp, 0.1);
                update(&v, zv, i < 2 ? 0.04 : 0.06);
            }
        }
        if (++tick % 40 == 0) {
            motion(s, hand);
        }
        // like an engine
        if (k % 4 == 3 && t >= s->info.t_eval && s_p[PHI][PHI] + s_p[PHI + 1][PHI + 1] < 9.0 * SIM_DEG * SIM_DEG) {
            // that shows nothing before its own sigma is below 3 degrees
            const double e2 = s_x[PHI] * s_x[PHI] + s_x[PHI + 1] * s_x[PHI + 1];
            se += e2;
            sp += s_p[PHI][PHI] + s_p[PHI + 1][PHI + 1];
            if (n == MAX_ERR) {
                abort();
            }
            err[n++] = sqrt(e2) / SIM_DEG;
        }
        if (ndrop < s->info.n_drops && t >= s->info.drop[ndrop].t1) {
            drop_err[ndrop] = hypot(s_x[POS], s_x[POS + 1]);
            drop_sig[ndrop++] = sqrt(s_p[POS][POS] + s_p[POS + 1][POS + 1]);
        }
    }
    if (n == 0) { // never good enough to show
        printf("%s,%u,%d,%d,-1,-1,-1,-1\n", sim_scenario_name(scenario), seed, gps, s_model);
        return 0;
    }
    qsort(err, (size_t)n, sizeof(*err), by_value);
    printf("%s,%u,%d,%d,%.4f,%.4f,%.4f,%.4f", sim_scenario_name(scenario), seed, gps, s_model, sqrt(sp / n) / SIM_DEG,
           sqrt(se / n) / SIM_DEG, err[(int)(0.95 * (n - 1))], err[n - 1]);
    for (int i = 0; i < ndrop; i++) {
        printf(",%.0f:%.2f:%.2f", s->info.drop[i].t1 - s->info.drop[i].t0, drop_err[i], drop_sig[i]);
    }
    putchar('\n');
    return 0;
}

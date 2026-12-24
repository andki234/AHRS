// SPDX-License-Identifier: GPL-3.0-or-later
// Adversarial test of the attitude engines. A case is a set of named numbers; every number has a neutral
// value, so a failing case can be shrunk by setting numbers back to neutral as long as it still fails.
//
//   attack.exe FAMILY FIRST COUNT       random cases of a family, prints those with a hazard
//   attack.exe FAMILY FIRST COUNT -s    the same, and shrinks each hazard (first engine that shows it)
//   attack.exe FAMILY FIRST COUNT -v    prints every case
//   attack.exe run name=value ...       one case
//   attack.exe trace name=value ...     one case as CSV, 5 lines per second
//
// simflight.c is included, not linked, to reach its sensor models with other flights and faults.
#include <stdio.h>

#include "engine_eskf.h"
#include "engine_robust.h"

#include "../simflight.c"

// ---------- case parameters ----------

#define PARAMS(X)                                                                                          \
    X(seed, 1) X(gps, 1) X(fl, 0)                                                                          \
    X(v, 50) X(bank, 0) X(dur, 60) X(gam, 0) X(turb, 0) X(calm, 1) X(wind, 0) X(wdir, 0)                    \
    X(shear, 0) X(sht, 100) X(shw, 0.12) X(acc, 0.5) X(beta, 0) X(cross, 0) X(rep, 1) X(rr, 12)             \
    X(n, 1) X(pr, 0) X(pwr, 0.7) X(stand, 30) X(hrate, 0) X(bump, 0) X(roll, 0)                                        \
    /* GPS: start, length, repeats, period; velocity and position offset; ramp instead of step */           \
    X(gt, 100) X(gd, 0) X(gn, 1) X(gp, 10) X(gvn, 0) X(gve, 0) X(gvd, 0) X(gpn, 0) X(gramp, 0)              \
    X(gage, 0) X(glag, 0) X(gsig, 1) X(gfrz, 0) X(glate, 0) X(gext, 0) X(first, 0)                          \
    X(dt0, 100) X(dtd, 0) X(dn, 1) X(dp, 60) X(lat, 58) X(lon, 15)                                          \
    /* IMU, from it on */                                                                                   \
    X(it, 100) X(igx, 0) X(igy, 0) X(igz, 0) X(iax, 0) X(iay, 0) X(iaz, 0) X(idur, 1e6) X(itemp, 0)         \
    X(itcg, 0) X(vlev, 0.2) X(vgyr, 0.5) X(vf, 50) X(vrec, 0.02) X(bba, 0) X(bbg, 0) X(drop, 0) X(hdrop, 0) \
    X(dup, 0) X(jit, 0) X(rate, 0) X(stop, 0) X(hstop, 0) X(stuck, -1) X(sat, 0)                            \
    /* compass */                                                                                           \
    X(mt, 100) X(md, 0) X(mx, 0) X(my, 0) X(mz, 0) X(mhard, 0) X(mcur, 0) X(decl, 0) X(dip, 71.6)            \
    X(mfield, 0.506) X(mag, 1) X(acal, 1)

enum {
#define X(name, def) P_##name,
    PARAMS(X)
#undef X
    NPAR
};
static const char *const NAME[NPAR] = {
#define X(name, def) #name,
    PARAMS(X)
#undef X
};
static const double NEUTRAL[NPAR] = {
#define X(name, def) def,
    PARAMS(X)
#undef X
};
typedef double par_t[NPAR];

// ---------- free flight: any attitude, for rolls and loops ----------
// Velocity stays along the path x axis; lift acts along -z. Rates follow from the force balance.

typedef struct {
    bool on;
    double r[3][3], v, n, p, alpha, fx, done, t;
    int leg;
} free_t;

typedef struct {
    par_t p;
    sim_t *s;
    free_t fr;
    double t_ev;     // end of the climb-out; fault times count from here
    double t_free;   // start of free flight, <0: none
    double pend;     // unreported time
    double lag[3];   // GPS velocity filter
    bool lag_on;
    ahrs_gnss_t frozen;
    bool have_frozen;
    ahrs_imu_t prev;
    double wind0[2];
    rng_t rx;
} atk_t;

static void rot_small(double r[3][3], const double w[3], double h)
{
    const double a[3] = {w[0] * h, w[1] * h, w[2] * h};
    const double t2 = a[0] * a[0] + a[1] * a[1] + a[2] * a[2];
    const double k1 = 1.0 - t2 / 6.0, k2 = 0.5 - t2 / 24.0;
    const double k[3][3] = {{0, -a[2], a[1]}, {a[2], 0, -a[0]}, {-a[1], a[0], 0}};
    double o[3][3] = {0};
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            double e = i == j ? 1.0 : 0.0;
            e += k1 * k[i][j];
            for (int m = 0; m < 3; m++) {
                e += k2 * k[i][m] * k[m][j];
            }
            o[i][j] = e;
        }
    }
    double q[3][3] = {0};
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            q[i][j] = r[i][0] * o[0][j] + r[i][1] * o[1][j] + r[i][2] * o[2][j];
        }
    }
    memcpy(r, q, sizeof(q));
}

static void free_begin(atk_t *a)
{
    sim_t *s = a->s;
    free_t *f = &a->fr;
    memset(f, 0, sizeof(*f));
    f->on = true;
    f->v = s->v.x;
    f->alpha = s->alpha.x;
    f->n = 1.0;
    const double cb = cos(s->bank.x), sb = sin(s->bank.x), cg = cos(s->gamma.x), sg = sin(s->gamma.x);
    const double cx = cos(s->chi), sx = sin(s->chi);
    const double p[3][3] = {
        {cg * cx, sb * sg * cx - cb * sx, cb * sg * cx + sb * sx},
        {cg * sx, sb * sg * sx + cb * cx, cb * sg * sx - sb * cx},
        {-sg, sb * cg, cb * cg},
    };
    memcpy(f->r, p, sizeof(p));
}

// Legs alternate: 0 level, 1 figure. pr != 0: roll at pr deg/s with load n; else loop with load n.
static void free_step(atk_t *a, double t)
{
    sim_t *s = a->s;
    free_t *f = &a->fr;
    const double pr = a->p[P_pr] * SIM_DEG, load = a->p[P_n];
    double ws[3] = {0}, fs[3] = {0};
    for (int k = 0; k < SUBSTEPS; k++) {
        const double phi = atan2(f->r[2][1], f->r[2][2]), gam = -asin(fmin(1, fmax(-1, f->r[2][0])));
        double nc = 0.0, pc = 0.0;
        if (f->leg % 2 == 1) {
            nc = load;
            pc = pr;
            if (fabs(f->done) > 2.0 * SIM_PI - (pr != 0.0 ? fabs(pr) * 0.15 : 0.1)) {
                f->leg++;
                f->t = 0.0;
            }
        } else {
            pc = fmax(-1.0, fmin(1.0, -1.5 * phi));
            nc = fmax(0.3, fmin(3.0, cos(gam) / fmax(0.3, cos(phi)) - gam * f->v / SIM_G * 0.5));
            if (cos(phi) < 0.0) {
                nc = 0.5;
            }
            if (f->t > 25.0 && f->leg / 2 < (int)a->p[P_rep]) {
                f->leg++;
                f->done = 0.0;
            }
        }
        f->t += H;
        f->p += H * 5.0 * (pc - f->p);
        f->n += H * 3.0 * (nc - f->n);
        f->fx += H * 1.0 * (fmax(-0.3, fmin(0.3, 0.05 * (a->p[P_v] - f->v))) - f->fx);
        const double fp[3] = {f->fx, 0.0, -f->n};
        double acc[3] = {0}, ab[3] = {0};
        for (int i = 0; i < 3; i++) {
            acc[i] = SIM_G * (f->r[i][0] * fp[0] + f->r[i][2] * fp[2] + (i == 2));
        }
        for (int j = 0; j < 3; j++) {
            ab[j] = f->r[0][j] * acc[0] + f->r[1][j] * acc[1] + f->r[2][j] * acc[2];
        }
        const double v = fmax(f->v, 12.0);
        const double w[3] = {f->p, -ab[2] / v, ab[1] / v};
        const double al = fmin(12.0 * SIM_DEG, 3.0 * SIM_DEG * 2500.0 / (v * v) * f->n);
        const double ald = 3.0 * (al - f->alpha);
        const double ca = cos(f->alpha), sa = sin(f->alpha);
        const double wb[3] = {ca * w[0] - sa * w[2], w[1] + ald, sa * w[0] + ca * w[2]};
        const double fb[3] = {ca * fp[0] - sa * fp[2], 0.0, sa * fp[0] + ca * fp[2]};
        for (int i = 0; i < 3; i++) {
            ws[i] += wb[i] / SUBSTEPS;
            fs[i] += fb[i] / SUBSTEPS;
        }
        f->done += H * (pr != 0.0 ? w[0] : w[1]);
        const double v0[3] = {s->tr.vel[0], s->tr.vel[1], s->tr.vel[2]};
        rot_small(f->r, w, H);
        f->v += H * ab[0];
        f->alpha += H * ald;
        for (int i = 0; i < 3; i++) {
            s->tr.vel[i] = f->v * f->r[i][0] + s->wind[i] * s->airborne.x;
        }
        move(s, v0, s->tr.vel);
    }
    (void)t;
    const double ca = cos(f->alpha), sa = sin(f->alpha);
    for (int i = 0; i < 3; i++) {
        s->tr.r[i][0] = ca * f->r[i][0] - sa * f->r[i][2];
        s->tr.r[i][1] = f->r[i][1];
        s->tr.r[i][2] = sa * f->r[i][0] + ca * f->r[i][2];
    }
    memcpy(s->tr.w, ws, sizeof(ws));
    memcpy(s->tr.f, fs, sizeof(fs));
    s->tr.airspeed = f->v;
    s->tr.roll = atan2(s->tr.r[2][1], s->tr.r[2][2]);
    s->tr.pitch = -asin(fmin(1.0, fmax(-1.0, s->tr.r[2][0])));
    s->tr.yaw = atan2(s->tr.r[1][0], s->tr.r[0][0]);
}

// ---------- flights ----------

enum { FL_TURN, FL_CIRCLE, FL_THERMAL, FL_SPEED, FL_SLIPTURN, FL_BUMP, FL_CARRY, FL_AIRSTART, FL_STAND, FL_CREEP,
       FL_AERO, FL_WEAVE, FL_REST };

static void build(atk_t *a)
{
    sim_t *s = a->s;
    const double *p = a->p;
    rng_t *r = &s->r_truth;
    const int fl = (int)p[P_fl];
    s->nseg = s->iseg = 0;
    s->info.n_drops = 0;
    s->fault = FAULT_NONE;
    seg_t c = ground();
    const double sgn = p[P_bank] < 0 ? -1.0 : 1.0, bank = fabs(p[P_bank]) * SIM_DEG;
    a->t_free = -1.0;
    if (fl != FL_AIRSTART) {
        c.power = fl == FL_CARRY || fl == FL_CREEP ? 0.0 : 0.25;
        push(s, &c, p[P_stand]);
    }
    if (fl == FL_STAND) { // engine running at p.pwr on the ground
        c.power = p[P_pwr];
        push(s, &c, p[P_dur]);
    }
    if (fl == FL_CARRY) {
        c.cross = 1.0;
        for (int i = 0; i < 3 * (int)p[P_rep]; i++) {
            c.hand = 1.0;
            c.bank = uni(r, -40.0, 40.0) * SIM_DEG;
            c.gamma = uni(r, -30.0, 30.0) * SIM_DEG;
            c.yaw_rate = uni(r, -40.0, 40.0) * SIM_DEG;
            c.bank_rate = c.gamma_rate = 60.0 * SIM_DEG;
            push(s, &c, uni(r, 0.5, 2.5));
        }
        c = ground();
        push(s, &c, 1.0 + 0.2 * p[P_stand]);
    }
    if (fl == FL_CREEP) { // the board or the aircraft is turned very slowly
        c.cross = 1.0;
        c.bank_rate = c.gamma_rate = p[P_hrate] * SIM_DEG;
        c.bank = p[P_bank] * SIM_DEG;
        push(s, &c, p[P_dur]);
        c = ground();
        c.bank_rate = p[P_hrate] * SIM_DEG;
        push(s, &c, 10.0);
        c = ground();
    }
    if (fl == FL_BUMP) {
        c.power = 0.3;
        for (int i = 0; i < 40; i++) {
            c.v = i % 10 == 9 ? 0.0 : uni(r, 2.0, 12.0);
            c.hand = p[P_bump];
            c.bank_rate = c.gamma_rate = 20.0 * SIM_DEG;
            c.bank = uni(r, -1.0, 1.0) * p[P_bump] * SIM_DEG;
            c.gamma = uni(r, -1.0, 1.0) * p[P_bump] * SIM_DEG;
            c.cross = 1.0;
            c.yaw_rate = i % 5 == 0 ? uni(r, -15.0, 15.0) * SIM_DEG : 0.0;
            push(s, &c, uni(r, 1.0, 5.0));
        }
        c = ground();
        push(s, &c, 5.0);
    }
    if (fl != FL_AIRSTART && fl != FL_REST) {
        const int run = s->nseg;
        takeoff(s, &c);
        s->seg[run].hand = p[P_roll]; // rough runway: 1 = 0.12 m/s, or about 0.05 g
        c.power = p[P_pwr];
    } else if (fl == FL_AIRSTART) {
        c.v = p[P_v];
        c.wind = 1.0;
        c.power = p[P_pwr];
        c.bank = sgn * bank;
        c.gamma = p[P_gam] * SIM_DEG;
        c.beta = p[P_beta] * SIM_DEG;
        c.cross = p[P_cross];
    }
    a->t_ev = fl == FL_AIRSTART ? 0.0 : script_time(s);
    c.turb = p[P_turb];
    c.bank_rate = p[P_rr] * SIM_DEG;
    if (fl != FL_REST) {
        c.v = p[P_v];
        c.v_rate = p[P_acc];
    }
    const int rep = (int)p[P_rep];
    switch (fl) {
    case FL_REST:
        push(s, &c, p[P_dur]);
        break;
    case FL_AERO:
        a->t_free = script_time(s) + 10.0;
        push(s, &c, 10.0 + 40.0 * rep + 60.0);
        break;
    case FL_THERMAL: // circling and short glides
        for (int i = 0; i < rep; i++) {
            c.bank = sgn * bank;
            c.gamma = p[P_gam] * SIM_DEG;
            push(s, &c, p[P_dur]);
            c.bank = 0.0;
            c.gamma = -2.0 * SIM_DEG;
            push(s, &c, 30.0);
        }
        break;
    case FL_SPEED:
        for (int i = 0; i < rep; i++) {
            c.v = p[P_v] - p[P_n] * 5.0;
            push(s, &c, p[P_dur]);
            c.v = p[P_v] + p[P_n] * 5.0;
            c.gamma = p[P_gam] * SIM_DEG;
            c.bank = sgn * bank;
            push(s, &c, p[P_dur]);
        }
        break;
    case FL_WEAVE:
        for (int i = 0; i < rep; i++) {
            c.bank = (i % 2 ? -1.0 : 1.0) * bank;
            push(s, &c, p[P_dur]);
        }
        break;
    default:
        if (fl != FL_AIRSTART) {
            push(s, &c, 20.0);
        }
        for (int i = 0; i < rep; i++) {
            c.bank = sgn * bank;
            c.gamma = p[P_gam] * SIM_DEG;
            c.beta = p[P_beta] * SIM_DEG;
            c.cross = p[P_cross];
            push(s, &c, p[P_dur]);
            c.bank = c.gamma = c.beta = c.cross = 0.0;
            push(s, &c, 30.0);
        }
    }
    c.gamma = 0.0;
    c.bank = 0.0;
    push(s, &c, 30.0);
    s->info.t_end = script_time(s);
    s->info.t_eval = 0.0;
    s->seg_end = s->seg[0].dur;

    const seg_t *c0 = &s->seg[0];
    s->v = (lag_t){c0->v, 0.0, 2.0};
    s->bank = (lag_t){c0->bank, 0.0, 4.0};
    s->gamma = (lag_t){c0->gamma, 0.0, 2.0};
    s->alpha.x = target_alpha(s);
    s->beta = (lag_t){c0->beta, 0.0, 1.5};
    s->cross = (lag_t){c0->cross, 0.0, 1.5};
    s->yaw_rate = (lag_t){0.0, 0.0, 1.5};
    s->airborne = (lag_t){c0->wind, 0.0, p[P_shw]};
    s->v_cmd = c0->v;
    s->bank_cmd = c0->bank;
    s->gamma_cmd = c0->gamma;
    s->chi_dot = course_rate(s);
}

static void vib_tone(sim_t *s, int i, double f, double lev, double gyr)
{
    rng_t *r = &s->r_imu;
    const double step = 2.0 * SIM_PI * f * H;
    s->vib_rc[i] = cos(step);
    s->vib_rs[i] = sin(step);
    for (int j = 0; j < 3; j++) {
        s->vib_a[i][j] = lev * uni(r, 0.3, 1.0) * sign(r);
        s->vib_g[i][j] = gyr * SIM_DEG * uni(r, 0.3, 1.0) * sign(r);
    }
}

static void atk_open(atk_t *a, const par_t p)
{
    memset(a, 0, sizeof(*a));
    memcpy(a->p, p, sizeof(par_t));
    // seed bits as in simflight: bit 0 accelerometer offset, bit 1 compass offset; chosen here directly
    const unsigned seed = (unsigned)p[P_seed] * 4u + (p[P_acal] > 0.5 ? 0u : 1u) + (p[P_mhard] > 0.5 ? 2u : 0u);
    sim_t *s = a->s = sim_open(1, seed, p[P_gps] > 0.5);
    rng_init(&a->rx, 77, seed, 9);
    build(a);
    s->wind[0] = p[P_wind] * cos(p[P_wdir] * SIM_DEG);
    s->wind[1] = p[P_wind] * sin(p[P_wdir] * SIM_DEG);
    s->tr.lat = p[P_lat] * SIM_DEG;
    s->tr.lon = p[P_lon] * SIM_DEG;
    kinematics(s, s->w_now, s->f_now);
    double total = 0.0;
    vib_tone(s, 0, p[P_vf], p[P_vlev], p[P_vgyr]);
    vib_tone(s, 1, p[P_vf] * 1.37, 0.4 * p[P_vlev], 0.4 * p[P_vgyr]);
    vib_tone(s, 2, 2.0 * p[P_vf], 0.5 * p[P_vlev], 0.5 * p[P_vgyr]);
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            total += 0.5 * s->vib_a[i][j] * s->vib_a[i][j];
        }
    }
    for (int i = 0; i < 3; i++) {
        s->vre[i] = typ(&s->r_imu, p[P_vrec]) * total;
    }
    const double d = p[P_decl] * SIM_DEG, i = p[P_dip] * SIM_DEG, F = p[P_mfield];
    s->earth[0] = F * cos(i) * cos(d);
    s->earth[1] = F * cos(i) * sin(d);
    s->earth[2] = F * sin(i);
    s->first_fix = p[P_first];
}

// Copy of truth_step with less or no pilot noise (p.calm) and a wind that changes (p.shear)
static void truth_step2(atk_t *a, double t)
{
    sim_t *s = a->s;
    const double calm = a->p[P_calm];
    while (s->iseg + 1 < s->nseg && t >= s->seg_end) {
        s->iseg++;
        s->seg_end += s->seg[s->iseg].dur;
    }
    const seg_t *c = &s->seg[s->iseg];
    rng_t *r = &s->r_truth;
    const bool air = s->v.x > 18.0 && c->wind > 0.0;
    const double g = air ? c->turb : 0.0, kn = air ? calm : 0.0;
    s->n_bank = ou_step(r, s->n_bank, 1.0, 1.5 + 2.0 * (g < 0.5), DT);
    s->n_gamma = ou_step(r, s->n_gamma, 1.0, 4.0, DT);
    s->n_alpha = ou_step(r, s->n_alpha, 1.0, 1.0, DT);
    s->n_beta = ou_step(r, s->n_beta, 1.0, 1.0, DT);
    s->n_v = ou_step(r, s->n_v, 1.0, 15.0, DT);
    s->n_yaw = ou_step(r, s->n_yaw, 1.0, 3.0, DT);
    for (int i = 0; i < 3; i++) {
        s->n_dv[i] = ou_step(r, s->n_dv[i], 1.0, c->hand > 0.0 ? 0.3 : 1.5, DT);
    }
    const double dv_n[3] = {0.35 * g, 0.35 * g, 1.2 * g};
    const double shear = t > a->t_ev + a->p[P_sht] ? a->p[P_shear] : 0.0;
    double w0[3] = {0}, f0[3] = {0}, v0[3] = {0}, ws[3] = {0}, fs[3] = {0};
    for (int k = 0; k < SUBSTEPS; k++) {
        memcpy(w0, s->w_now, sizeof(w0));
        memcpy(f0, s->f_now, sizeof(f0));
        memcpy(v0, s->tr.vel, sizeof(v0));
        const double cd = s->chi_dot;
        s->v_cmd = toward(s->v_cmd, c->v, c->v_rate * H);
        s->bank_cmd = toward(s->bank_cmd, c->bank, c->bank_rate * H);
        s->gamma_cmd = toward(s->gamma_cmd, c->gamma, c->gamma_rate * H);
        lag_step(&s->v, s->v_cmd + kn * 0.8 * s->n_v);
        lag_step(&s->airborne, c->wind + (c->wind > 0.0 ? shear : 0.0));
        lag_step(&s->bank, s->bank_cmd + kn * (0.7 + 4.0 * g) * SIM_DEG * s->n_bank);
        lag_step(&s->gamma, s->gamma_cmd + kn * (0.3 + 0.7 * g) * SIM_DEG * s->n_gamma);
        lag_step(&s->alpha, target_alpha(s) + g * SIM_DEG * s->n_alpha);
        lag_step(&s->beta, c->beta + kn * (0.3 + 2.0 * g) * SIM_DEG * s->n_beta);
        lag_step(&s->cross, c->cross);
        lag_step(&s->yaw_rate, c->yaw_rate + kn * 0.25 * SIM_DEG * s->n_yaw);
        for (int i = 0; i < 3; i++) {
            lag_step(&s->dv[i], (dv_n[i] + 0.12 * c->hand) * s->n_dv[i]);
        }
        s->chi_dot = course_rate(s);
        s->chi += 0.5 * H * (cd + s->chi_dot);
        kinematics(s, s->w_now, s->f_now);
        move(s, v0, s->tr.vel);
        for (int i = 0; i < 3; i++) {
            ws[i] += 0.5 * (w0[i] + s->w_now[i]) / SUBSTEPS;
            fs[i] += 0.5 * (f0[i] + s->f_now[i]) / SUBSTEPS;
        }
    }
    memcpy(s->tr.w, ws, sizeof(ws));
    memcpy(s->tr.f, fs, sizeof(fs));
    s->tr.airspeed = s->v.x;
    s->tr.roll = atan2(s->tr.r[2][1], s->tr.r[2][2]);
    s->tr.pitch = -asin(fmin(1.0, fmax(-1.0, s->tr.r[2][0])));
    s->tr.yaw = atan2(s->tr.r[1][0], s->tr.r[0][0]);
}

// ---------- faults ----------

static bool in_burst(double x, double t0, double len, double n, double period, double *since)
{
    x -= t0;
    if (len <= 0.0 || x < 0.0) {
        return false;
    }
    const double k = floor(x / period);
    *since = x - k * period;
    return k < n && *since < len;
}

static bool gps_fault(atk_t *a, double x, ahrs_gnss_t *m) // false: no message
{
    const double *p = a->p;
    double q = 0.0;
    if (in_burst(x, p[P_dt0], p[P_dtd], p[P_dn], p[P_dp], &q)) {
        return false;
    }
    if (!m->valid) {
        return true;
    }
    if (p[P_glag] > 0.0) { // receiver smooths its velocity
        for (int i = 0; i < 3; i++) {
            a->lag[i] = a->lag_on ? a->lag[i] + 0.2 / (0.2 + p[P_glag]) * ((double)m->vel_ned[i] - a->lag[i])
                                  : (double)m->vel_ned[i];
            m->vel_ned[i] = (float)a->lag[i];
        }
        a->lag_on = true;
    }
    if (in_burst(x, p[P_gt], p[P_gd], p[P_gn], p[P_gp], &q)) {
        const double k = p[P_gramp] > 0.5 ? q / p[P_gd] : 1.0;
        m->vel_ned[0] += (float)(k * p[P_gvn]);
        m->vel_ned[1] += (float)(k * p[P_gve]);
        m->vel_ned[2] += (float)(k * p[P_gvd]);
        m->lat_deg += p[P_gpn] * k / 111120.0;
        m->pos_sigma_m *= (float)p[P_gsig];
        m->vel_sigma_mps *= (float)p[P_gsig];
        m->age_s += (float)p[P_gage];
        if (p[P_gfrz] > 0.5) {
            if (!a->have_frozen) {
                a->frozen = *m;
                a->have_frozen = true;
            }
            *m = a->frozen;
            if (p[P_gfrz] > 1.5) { // last digits still alternate
                m->vel_ned[0] += 0.001f * (float)gauss(&a->rx);
            }
        } else {
            a->have_frozen = false;
        }
    }
    return true;
}

static void imu_fault(atk_t *a, double x, sim_sample_t *o)
{
    const double *p = a->p;
    ahrs_imu_t *m = &o->imu;
    const bool on = x >= p[P_it] && x < p[P_it] + p[P_idur];
    for (int i = 0; i < 3; i++) {
        m->gyro[i] += (float)(p[P_bbg] * SIM_DEG * gauss(&a->rx) * a->s->power);
        m->acc[i] += (float)(p[P_bba] * gauss(&a->rx) * a->s->power);
    }
    if (on) {
        const double heat = p[P_itemp] * (1.0 - exp(-(x - p[P_it]) / 20.0));
        m->temp_c += (float)heat;
        for (int i = 0; i < 3; i++) {
            // the sensor's own temperature coefficient, plus itcg for what a gradient or hysteresis adds
            const double own = a->s->gtc[i] / SIM_DEG;
            m->gyro[i] += (float)((p[P_igx + i] + (own + (i == 2 ? -1.0 : 1.0) * p[P_itcg]) * heat) * SIM_DEG);
            m->acc[i] += (float)p[P_iax + i];
        }
        if (p[P_stuck] >= 0.0) {
            const int k = (int)p[P_stuck];
            *(k < 3 ? &m->gyro[k] : &m->acc[k - 3]) = k < 3 ? a->prev.gyro[k] : a->prev.acc[k - 3];
        }
    }
    if (p[P_sat] > 0.0) { // a smaller range than the engine believes
        for (int i = 0; i < 3; i++) {
            m->acc[i] = (float)fmax(-p[P_sat], fmin(p[P_sat], (double)m->acc[i]));
        }
    }
    a->pend += DT;
    // dropped (dt tells), silently dropped (dt nominal), stream stopped
    if (uni(&a->rx, 0, 1) < p[P_drop] || (x >= p[P_it] && x < p[P_it] + p[P_stop])) {
        o->has_imu = false;
    }
    if (uni(&a->rx, 0, 1) < p[P_hdrop] || (x >= p[P_it] && x < p[P_it] + p[P_hstop])) {
        o->has_imu = false;
        a->pend = 0.0;
    }
    if (o->has_imu) {
        m->dt = (float)(a->pend * (1.0 + p[P_rate]) + p[P_jit] * uni(&a->rx, -DT, DT));
        a->pend = 0.0;
        a->prev = *m;
    }
}

static bool atk_step(atk_t *a, sim_sample_t *o)
{
    sim_t *s = a->s;
    const double *p = a->p;
    s->k++;
    const double t = (double)s->k * DT, x = t - a->t_ev;
    if (t > s->info.t_end) {
        return false;
    }
    if (a->t_free >= 0.0 && t >= a->t_free) {
        if (!a->fr.on) {
            free_begin(a);
        }
        free_step(a, t);
    } else {
        truth_step2(a, t);
    }
    memset(o, 0, sizeof(*o));
    o->t = t;
    o->truth = s->tr;
    o->has_imu = true;
    imu_sample(s, t, &o->imu);
    imu_fault(a, x, o);

    s->mag_phase += 80.0 * DT;
    if (s->mag_phase >= 1.0) {
        s->mag_phase -= 1.0;
        o->has_mag = p[P_mag] > 0.5;
        double b[3] = {0}, e[3] = {0};
        for (int j = 0; j < 3; j++) {
            b[j] = s->tr.r[0][j] * s->earth[0] + s->tr.r[1][j] * s->earth[1] + s->tr.r[2][j] * s->earth[2];
        }
        for (int i = 0; i < 3; i++) {
            e[i] = s->hard[i] + 0.0035 * gauss(&s->r_mag);
            for (int j = 0; j < 3; j++) {
                e[i] += s->soft[i][j] * b[j];
            }
        }
        if (x >= p[P_mt] && x < p[P_mt] + p[P_md]) {
            e[0] += p[P_mx];
            e[1] += p[P_my];
            e[2] += p[P_mz];
        }
        e[1] += p[P_mcur] * s->power; // field of a supply current that follows engine power
        for (int i = 0; i < 3; i++) {
            o->mag.field[i] = quantise(e[i], 1.0 / 6842.0, 4.0);
        }
    }

    if (s->gps && t >= s->next_fix) {
        s->next_fix += 0.2;
        ahrs_gnss_t m = {0};
        gnss_measure(s, t, &m);
        const double real = (double)m.age_s;
        if (gps_fault(a, x, &m) && s->qn < GNSS_QUEUE) {
            double q = 0.0, extra = in_burst(x, p[P_gt], p[P_gd], p[P_gn], p[P_gp], &q) ? p[P_gext] : 0.0;
            m.age_s += p[P_glate] > 0.5 ? 0.0f : (float)extra; // glate: the extra latency is not reported
            s->queue[s->qn] = m;
            s->due[s->qn++] = t + real + extra;
        }
    }
    if (s->qn > 0 && t >= s->due[0]) {
        o->has_gnss = true;
        o->gnss = s->queue[0];
        s->qn--;
        memmove(&s->queue[0], &s->queue[1], (size_t)s->qn * sizeof(s->queue[0]));
        memmove(&s->due[0], &s->due[1], (size_t)s->qn * sizeof(s->due[0]));
    }
    return true;
}

// ---------- judging ----------

typedef struct {
    double shown, total, hazard, max_err, sig_at_max, t_max, t_first, head_haz, head_max, pos_haz, pos_max;
    double caught, blind, hidden; // hazard time where the other engine disagrees > 5 deg, agrees, shows nothing
    double alone;    // disagreement > 5 deg while this engine is within 5 deg: false alarm
    double end_mode;
    double exceed;   // time with error > 3 sigma
    double over5;    // time with error > 5 deg shown, whatever sigma says
} res_t;

typedef struct {
    res_t e[2];
    double dis_total, dis_n; // disagreement > 5 deg with both shown; time with both shown
    double dis3;             // disagreement lasting 3 s
    double dis_run;
} pair_t;

static const ahrs_engine_t *const ENG[2] = {&ahrs_engine_eskf, &ahrs_engine_robust};

static double angle(const double a[3], const double b[3])
{
    const double c[3] = {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
    return atan2(sqrt(c[0] * c[0] + c[1] * c[1] + c[2] * c[2]), a[0] * b[0] + a[1] * b[1] + a[2] * b[2]) / SIM_DEG;
}

static bool down_of(const ahrs_output_t *o, double d[3])
{
    const double q[4] = {(double)o->q[0], (double)o->q[1], (double)o->q[2], (double)o->q[3]};
    d[0] = 2.0 * (q[1] * q[3] - q[0] * q[2]);
    d[1] = 2.0 * (q[2] * q[3] + q[0] * q[1]);
    d[2] = q[0] * q[0] - q[1] * q[1] - q[2] * q[2] + q[3] * q[3];
    const double n = d[0] * d[0] + d[1] * d[1] + d[2] * d[2];
    return n > 0.8 && n < 1.2;
}

static double yaw_of(const ahrs_output_t *o)
{
    const double q[4] = {(double)o->q[0], (double)o->q[1], (double)o->q[2], (double)o->q[3]};
    return atan2(2.0 * (q[1] * q[2] + q[0] * q[3]), q[0] * q[0] + q[1] * q[1] - q[2] * q[2] - q[3] * q[3]);
}

static void run_case(const par_t p, pair_t *res, bool trace)
{
    static atk_t a;
    atk_open(&a, p);
    void *mem[2];
    for (int i = 0; i < 2; i++) {
        mem[i] = malloc(ENG[i]->state_size);
        if (!mem[i]) {
            abort();
        }
        memset(mem[i], 0xA5, ENG[i]->state_size);
        ENG[i]->init(mem[i]);
    }
    memset(res, 0, sizeof(*res));
    res->e[0].t_first = res->e[1].t_first = -1.0;
    if (trace) {
        printf("t,x,roll,pitch,yaw,v,mode_e,err_e,sig_e,hv_e,herr_e,hsig_e,mode_r,err_r,sig_r,hv_r,herr_r,hsig_r,dis,"
               "bex,bey,bez,pose,posr,psig_e\n");
    }
    sim_sample_t o = {0};
    for (unsigned k = 1; atk_step(&a, &o); k++) {
        for (int i = 0; i < 2; i++) {
            if (o.has_imu) {
                ENG[i]->imu(mem[i], &o.imu);
            }
            if (o.has_mag) {
                ENG[i]->mag(mem[i], &o.mag);
            }
            if (o.has_gnss) {
                ENG[i]->gnss(mem[i], &o.gnss);
            }
        }
        if (k % 8 != 0) {
            continue;
        }
        const double step = 8.0 * DT;
        double d[2][3] = {0}, err[2] = {0}, herr[2] = {0}, pe[2] = {0}, dis = 0.0;
        bool sh[2] = {0}, haz[2] = {0};
        ahrs_output_t out[2] = {0};
        for (int i = 0; i < 2; i++) {
            res_t *r = &res->e[i];
            ENG[i]->get(mem[i], &out[i]);
            const ahrs_output_t *u = &out[i];
            sh[i] = u->mode != AHRS_ALIGN && u->mode != AHRS_FAIL;
            const bool good = down_of(u, d[i]);
            err[i] = good ? angle(d[i], o.truth.r[2]) : 180.0;
            herr[i] = fabs(remainder(yaw_of(u) - o.truth.yaw, 2.0 * SIM_PI)) / SIM_DEG;
            pe[i] = hypot((u->lat_deg * SIM_DEG - o.truth.lat) * 6371000.0,
                          remainder(u->lon_deg * SIM_DEG - o.truth.lon, 2.0 * SIM_PI) * 6371000.0 * cos(o.truth.lat));
            r->total += step;
            r->end_mode = u->mode;
            const double sg = (double)u->tilt_sigma_deg;
            haz[i] = sh[i] && err[i] > 5.0 && !(sg >= err[i] / 3.0);
            if (sh[i]) {
                r->shown += step;
                r->exceed += err[i] > 3.0 * sg ? step : 0.0;
                r->over5 += err[i] > 5.0 ? step : 0.0;
                if (haz[i]) {
                    r->hazard += step;
                    if (r->t_first < 0.0) {
                        r->t_first = o.t - a.t_ev;
                    }
                }
                if (err[i] > r->max_err) {
                    r->max_err = err[i];
                    r->sig_at_max = sg;
                    r->t_max = o.t - a.t_ev;
                }
                // Heading is meaningless close to the vertical
                if (u->heading_valid && fabs(o.truth.pitch) < 1.0 && herr[i] > 10.0 &&
                    herr[i] > 3.0 * (double)u->heading_sigma_deg) {
                    r->head_haz += step;
                    r->head_max = fmax(r->head_max, herr[i]);
                }
            }
            if (u->nav_valid && !(pe[i] < 30.0) && !(pe[i] < 3.0 * (double)u->pos_sigma_m)) {
                r->pos_haz += step;
                r->pos_max = fmax(r->pos_max, pe[i]);
            }
        }
        if (sh[0] && sh[1]) {
            dis = angle(d[0], d[1]);
            res->dis_n += step;
            res->dis_total += dis > 5.0 ? step : 0.0;
            res->dis_run = dis > 5.0 ? res->dis_run + step : 0.0;
            res->dis3 = fmax(res->dis3, res->dis_run);
        }
        for (int i = 0; i < 2; i++) {
            if (haz[i]) {
                *(!sh[1 - i] ? &res->e[i].hidden : dis > 5.0 ? &res->e[i].caught : &res->e[i].blind) += step;
            } else if (sh[0] && sh[1] && dis > 5.0 && err[i] < 5.0) {
                res->e[i].alone += step;
            }
        }
        if (trace && k % 80 == 0) {
            printf("%.2f,%.2f,%.1f,%.1f,%.1f,%.1f,%d,%.2f,%.2f,%d,%.1f,%.1f,%d,%.2f,%.2f,%d,%.1f,%.1f,%.1f,"
                   "%.3f,%.3f,%.3f,"
                   "%.1f,%.1f,%.1f\n",
                   o.t, o.t - a.t_ev, o.truth.roll / SIM_DEG, o.truth.pitch / SIM_DEG, o.truth.yaw / SIM_DEG,
                   o.truth.airspeed, (int)out[0].mode, err[0], (double)out[0].tilt_sigma_deg, out[0].heading_valid,
                   herr[0], (double)out[0].heading_sigma_deg, (int)out[1].mode, err[1],
                   (double)out[1].tilt_sigma_deg, out[1].heading_valid, herr[1], (double)out[1].heading_sigma_deg,
                   dis, (double)out[0].gyro_bias[0] / SIM_DEG, (double)out[0].gyro_bias[1] / SIM_DEG,
                   (double)out[0].gyro_bias[2] / SIM_DEG, out[0].nav_valid ? pe[0] : -1.0,
                   out[1].nav_valid ? pe[1] : -1.0, (double)out[0].pos_sigma_m);
        }
    }
    free(mem[0]);
    free(mem[1]);
    sim_close(a.s);
}

// ---------- random cases ----------

static double pick(rng_t *r, double a, double b, double c)
{
    const double u = uni(r, 0, 3);
    return u < 1 ? a : u < 2 ? b : c;
}

static void base_flight(par_t p, rng_t *r)
{
    p[P_v] = uni(r, 40, 65);
    p[P_bank] = sign(r) * uni(r, 0, 1) * 45.0;
    p[P_dur] = uni(r, 30, 150);
    p[P_rep] = 1 + floor(uni(r, 0, 2));
    p[P_wind] = uni(r, 0, 12);
    p[P_wdir] = uni(r, 0, 360);
    p[P_turb] = uni(r, 0, 1) < 0.5 ? 0.0 : uni(r, 0, 1);
    p[P_acal] = uni(r, 0, 1) < 0.5;
    p[P_mhard] = uni(r, 0, 1) < 0.5;
}

static const char *const FAMILIES[] = {"plain", "gout", "gramp", "gage", "gfreeze", "gdrop", "gfirst", "gplace",
                                       "bias", "vib", "stuck", "timing", "istop", "gentle", "steep", "aero",
                                       "speed", "slipturn", "shear", "thermal", "slow", "bump", "carry", "airstart",
                                       "stand", "creep", "mag", "weave", "sat", "calm", "glag", NULL};

static bool make_case(const char *fam, unsigned n, par_t p)
{
    int f = 0;
    while (FAMILIES[f] && strcmp(FAMILIES[f], fam) != 0) {
        f++;
    }
    if (!FAMILIES[f]) {
        return false;
    }
#define IS(x) (strcmp(fam, x) == 0)
    rng_t rr = {0}, *r = &rr;
    rng_init(r, 1000u + (unsigned)f, n, 7);
    memcpy(p, NEUTRAL, sizeof(par_t));
    p[P_seed] = n;
    base_flight(p, r);
    p[P_gt] = uni(r, 10, 90);
    if (IS("gout")) {
        p[P_gd] = pick(r, uni(r, 0.2, 1.0), uni(r, 1, 2.5), uni(r, 2.5, 5));
        p[P_gn] = 1 + floor(uni(r, 0, 8));
        p[P_gp] = p[P_gd] + uni(r, 0.3, 10);
        const double mv = pick(r, uni(r, 0.5, 3), uni(r, 3, 10), uni(r, 10, 60)), an = uni(r, 0, 2 * SIM_PI);
        p[P_gvn] = mv * cos(an);
        p[P_gve] = mv * sin(an);
        p[P_gvd] = pick(r, 0, 0, uni(r, -5, 5));
        p[P_gpn] = pick(r, 0, uni(r, 5, 100), uni(r, 100, 2000));
    } else if (IS("gramp")) { // velocity walks away and comes back; accuracy fields say all is well
        p[P_gd] = uni(r, 3, 60);
        p[P_gramp] = 1;
        p[P_gn] = 1 + floor(uni(r, 0, 4));
        p[P_gp] = p[P_gd] + uni(r, 0.5, 20);
        const double mv = p[P_gd] * uni(r, 0.1, 2.0), an = uni(r, 0, 2 * SIM_PI);
        p[P_gvn] = mv * cos(an);
        p[P_gve] = mv * sin(an);
    } else if (IS("gage")) {
        p[P_gd] = 1000;
        p[P_gt] = -200;
        p[P_gage] = uni(r, -0.09, 0.4);
        p[P_gext] = pick(r, 0, uni(r, 0, 0.4), 0);
        p[P_glate] = 1;
    } else if (IS("glag")) {
        p[P_glag] = uni(r, 0.2, 2.0);
    } else if (IS("gfreeze")) {
        p[P_gfrz] = 1 + floor(uni(r, 0, 2));
        p[P_gd] = uni(r, 0.5, 40);
        p[P_gsig] = pick(r, 1, 0.01, 4);
    } else if (IS("gdrop")) {
        p[P_dt0] = uni(r, 10, 60);
        p[P_dtd] = pick(r, uni(r, 0.3, 3), uni(r, 3, 60), uni(r, 60, 600));
        p[P_dn] = 1 + floor(uni(r, 0, 10));
        p[P_dp] = p[P_dtd] + uni(r, 0.3, 10);
        p[P_dur] = uni(r, 60, 400);
    } else if (IS("gfirst")) {
        p[P_first] = uni(r, 60, 400);
        p[P_dur] = uni(r, 60, 300);
    } else if (IS("gplace")) {
        p[P_lat] = pick(r, uni(r, -1, 1) * 0.02, uni(r, 75, 88.8), uni(r, -60, 60));
        p[P_lon] = pick(r, 179.99, -179.99, uni(r, -180, 180));
        p[P_dip] = atan(2 * tan(p[P_lat] * SIM_DEG)) / SIM_DEG;
        p[P_decl] = uni(r, -20, 20);
    } else if (IS("bias")) {
        const double g = pick(r, uni(r, 0, 0.3), uni(r, 0.3, 1.5), uni(r, 1.5, 6));
        p[P_gps] = uni(r, 0, 1) < 0.5;
        p[P_it] = uni(r, 5, 80);
        p[P_igx + (int)uni(r, 0, 3)] = sign(r) * g;
        p[P_iax + (int)uni(r, 0, 3)] = pick(r, 0, 0, sign(r) * uni(r, 0.01, 0.15));
        if (uni(r, 0, 1) < 0.4) {
            p[P_itemp] = uni(r, -25, 25);
            p[P_itcg] = uni(r, -0.03, 0.03);
        }
    } else if (IS("vib")) {
        p[P_gps] = uni(r, 0, 1) < 0.5;
        p[P_vf] = pick(r, uni(r, 15, 200), 417.0 * (1 + floor(uni(r, 0, 2))) + uni(r, -3, 3), 208.5 + uni(r, -2, 2));
        p[P_vlev] = uni(r, 0.2, 3);
        p[P_vgyr] = uni(r, 0.2, 5);
        p[P_vrec] = uni(r, 0, 0.005); // g per g2, more would be contrived
        p[P_bba] = pick(r, 0, uni(r, 0, 0.3), 0);
        p[P_bbg] = pick(r, 0, uni(r, 0, 3), 0);
    } else if (IS("stuck")) {
        p[P_gps] = uni(r, 0, 1) < 0.5;
        p[P_stuck] = floor(uni(r, 0, 6));
        p[P_it] = uni(r, 5, 80);
        p[P_idur] = pick(r, uni(r, 0.05, 0.6), uni(r, 0.6, 5), 1e6);
    } else if (IS("timing")) {
        p[P_gps] = uni(r, 0, 1) < 0.5;
        p[P_rate] = uni(r, -0.02, 0.02);
        p[P_jit] = pick(r, 0, uni(r, 0, 0.9), 0);
        p[P_drop] = pick(r, 0, uni(r, 0, 0.3), 0);
        p[P_hdrop] = pick(r, 0, uni(r, 0, 0.05), 0);
        p[P_rr] = uni(r, 10, 60);
    } else if (IS("istop")) {
        p[P_gps] = uni(r, 0, 1) < 0.5;
        p[P_it] = uni(r, 15, 60);
        p[uni(r, 0, 1) < 0.5 ? P_stop : P_hstop] = pick(r, uni(r, 0.02, 0.3), uni(r, 0.3, 1.5), uni(r, 1.5, 20));
        p[P_rr] = uni(r, 10, 60);
    } else if (IS("gentle")) {
        p[P_gps] = uni(r, 0, 1) < 0.3;
        p[P_fl] = FL_CIRCLE;
        p[P_bank] = sign(r) * uni(r, 0.5, 8);
        p[P_dur] = uni(r, 300, 1200);
        p[P_rep] = 1;
        p[P_calm] = uni(r, 0, 1);
        p[P_turb] = 0;
    } else if (IS("calm")) { // nothing moves: smooth evening air, engine off or a smooth electric motor
        p[P_gps] = uni(r, 0, 1) < 0.2;
        p[P_fl] = FL_CIRCLE;
        p[P_bank] = sign(r) * uni(r, 0, 4);
        p[P_rr] = pick(r, 12, uni(r, 0.02, 0.5), 2);
        p[P_dur] = uni(r, 60, 900);
        p[P_calm] = pick(r, 0, uni(r, 0, 0.05), uni(r, 0, 0.2));
        p[P_turb] = 0;
        p[P_pwr] = pick(r, 0, 0, 0.2);
        p[P_vlev] = uni(r, 0, 0.1);
        p[P_vgyr] = uni(r, 0, 0.2);
    } else if (IS("steep")) {
        p[P_gps] = uni(r, 0, 1) < 0.5;
        p[P_bank] = sign(r) * uni(r, 40, 62);
        p[P_gam] = uni(r, -8, 5);
        p[P_rep] = 1 + floor(uni(r, 0, 5));
        p[P_dur] = uni(r, 10, 120);
        p[P_rr] = uni(r, 15, 60);
    } else if (IS("aero")) {
        p[P_gps] = uni(r, 0, 1) < 0.5;
        p[P_fl] = FL_AERO;
        p[P_rep] = 1 + floor(uni(r, 0, 5));
        p[P_v] = uni(r, 60, 75);
        if (uni(r, 0, 1) < 0.5) {
            p[P_pr] = sign(r) * uni(r, 40, 200);
            p[P_n] = uni(r, 0.5, 2.0);
        } else {
            p[P_n] = uni(r, 3, 4.5);
        }
    } else if (IS("speed")) {
        p[P_gps] = uni(r, 0, 1) < 0.4;
        p[P_fl] = FL_SPEED;
        p[P_rep] = 2 + floor(uni(r, 0, 12));
        p[P_n] = uni(r, 0.5, 3);
        p[P_v] = uni(r, 42, 60);
        p[P_acc] = pick(r, uni(r, 0.05, 0.3), uni(r, 0.3, 1), uni(r, 1, 3));
        p[P_dur] = uni(r, 5, 150);
        p[P_gam] = uni(r, -5, 6);
        p[P_bank] = pick(r, 0, p[P_bank], p[P_bank] * 0.3);
    } else if (IS("slipturn")) {
        p[P_gps] = uni(r, 0, 1) < 0.4;
        p[P_bank] = sign(r) * uni(r, 5, 35);
        p[P_beta] = uni(r, -15, 15);
        p[P_cross] = uni(r, -0.6, 1);
        p[P_dur] = uni(r, 20, 240);
    } else if (IS("shear")) {
        p[P_gps] = uni(r, 0, 1) < 0.5;
        p[P_wind] = uni(r, 3, 20);
        p[P_shear] = uni(r, -3, 2);
        p[P_sht] = uni(r, 10, 120);
        p[P_shw] = uni(r, 0.05, 1);
        p[P_dur] = uni(r, 60, 300);
    } else if (IS("thermal")) {
        p[P_gps] = uni(r, 0, 1) < 0.4;
        p[P_fl] = FL_THERMAL;
        p[P_v] = uni(r, 24, 34);
        p[P_bank] = sign(r) * uni(r, 25, 48);
        p[P_gam] = uni(r, -2, 5);
        p[P_dur] = uni(r, 60, 400);
        p[P_rep] = 4;
        p[P_pwr] = 0;
        p[P_turb] = uni(r, 0, 1.2);
    } else if (IS("slow")) { // headwind close to the airspeed: small ground speed in the air
        p[P_gps] = uni(r, 0, 1) < 0.8;
        p[P_v] = uni(r, 19, 30);
        p[P_wind] = uni(r, 8, 22);
        p[P_bank] = sign(r) * uni(r, 0, 25);
        p[P_dur] = uni(r, 60, 300);
    } else if (IS("bump")) {
        p[P_gps] = uni(r, 0, 1) < 0.5;
        p[P_fl] = FL_BUMP;
        p[P_bump] = uni(r, 0.5, 6);
    } else if (IS("carry")) {
        p[P_gps] = uni(r, 0, 1) < 0.5;
        p[P_fl] = FL_CARRY;
        p[P_rep] = 1 + floor(uni(r, 0, 20));
        p[P_stand] = uni(r, 3, 30);
    } else if (IS("airstart")) {
        p[P_gps] = uni(r, 0, 1) < 0.6;
        p[P_fl] = FL_AIRSTART;
        p[P_first] = pick(r, 0, uni(r, 0, 60), uni(r, 60, 300));
        p[P_dur] = uni(r, 60, 400);
        p[P_calm] = pick(r, 1, uni(r, 0, 1), 0);
        p[P_beta] = pick(r, 0, 0, uni(r, -10, 10));
        p[P_gam] = uni(r, -5, 5);
        p[P_pwr] = pick(r, 0, 0.7, 1);
    } else if (IS("stand")) {
        p[P_gps] = uni(r, 0, 1) < 0.5;
        p[P_fl] = FL_STAND;
        p[P_dur] = uni(r, 300, 1200);
        p[P_pwr] = uni(r, 0.2, 1);
        p[P_vlev] = uni(r, 0.1, 1);
        p[P_vgyr] = uni(r, 0.1, 2);
        p[P_vf] = uni(r, 20, 60);
        p[P_vrec] = uni(r, 0, 0.005); // g per g2, more would be contrived
    } else if (IS("creep")) {
        p[P_gps] = uni(r, 0, 1) < 0.4;
        p[P_fl] = FL_CREEP;
        p[P_hrate] = pick(r, uni(r, 0.01, 0.1), uni(r, 0.1, 0.5), uni(r, 0.5, 2));
        p[P_bank] = sign(r) * uni(r, 2, 60);
        p[P_dur] = fmin(900, fabs(p[P_bank]) / p[P_hrate] + 5);
        p[P_stand] = uni(r, 0, 1) < 0.5 ? 0.01 : 20;
    } else if (IS("mag")) {
        p[P_gps] = uni(r, 0, 1) < 0.5;
        p[P_mt] = uni(r, -100, 100);
        p[P_md] = pick(r, uni(r, 1, 30), uni(r, 30, 200), 1e5);
        p[P_mx] = uni(r, -0.3, 0.3);
        p[P_my] = uni(r, -0.3, 0.3);
        p[P_mz] = uni(r, -0.3, 0.3);
        p[P_mcur] = pick(r, 0, uni(r, -0.3, 0.3), 0);
        p[P_decl] = uni(r, -20, 20);
        p[P_dip] = uni(r, 0, 1) < 0.3 ? uni(r, 78, 90) : 71.6;
        p[P_mfield] = uni(r, 0.45, 0.6);
    } else if (IS("weave")) {
        p[P_gps] = uni(r, 0, 1) < 0.4;
        p[P_fl] = FL_WEAVE;
        p[P_dur] = uni(r, 3, 40);
        p[P_rep] = 10 + floor(uni(r, 0, 30));
        p[P_rr] = uni(r, 10, 60);
    } else if (IS("sat")) {
        p[P_gps] = uni(r, 0, 1) < 0.5;
        p[P_vlev] = uni(r, 3, 12);
        p[P_vf] = uni(r, 20, 90);
        p[P_vgyr] = uni(r, 1, 20);
    }
    if (p[P_gps] < 0.5) {
        p[P_gd] = 0;
    }
#undef IS
    return true;
}

static void print_case(const par_t p)
{
    for (int i = 0; i < NPAR; i++) {
        if (p[i] != NEUTRAL[i]) {
            printf(" %s=%.6g", NAME[i], p[i]);
        }
    }
}

static void print_result(const pair_t *r)
{
    for (int i = 0; i < 2; i++) {
        const res_t *e = &r->e[i];
        printf("  %-6s shown %.0f/%.0fs HAZ %.1fs (from %.0f) max %.1f deg sig %.1f at %.0f | "
               ">5deg %.0fs >3sig %.0fs | head "
               "%.0fs %.0f deg | pos %.0fs %.0fm | caught %.1f same %.1f hidden %.1f alone %.1f mode %d\n",
               ENG[i]->name, e->shown, e->total, e->hazard, e->t_first, e->max_err, e->sig_at_max, e->t_max, e->over5,
               e->exceed, e->head_haz, e->head_max, e->pos_haz, e->pos_max, e->caught, e->blind, e->hidden, e->alone,
               (int)e->end_mode);
    }
}

// Set numbers back to neutral, or halfway, while the hazard (at least a third of it) stays
static void shrink(par_t p, int eng, double want)
{
    pair_t r = {0};
    for (int pass = 0; pass < 2; pass++) {
        for (int i = 1; i < NPAR; i++) {
            if (p[i] == NEUTRAL[i]) {
                continue;
            }
            const double old = p[i];
            for (int half = 0; half < 2; half++) {
                p[i] = half ? 0.5 * (old + NEUTRAL[i]) : NEUTRAL[i];
                if (half && (i == P_fl || i == P_gps || i == P_rep || i == P_gn || i == P_dn || i == P_stuck ||
                             i == P_gfrz || i == P_mag || i == P_acal || i == P_mhard)) {
                    p[i] = old;
                    break;
                }
                run_case(p, &r, false);
                if (r.e[eng].hazard >= want) {
                    break;
                }
                p[i] = old;
            }
        }
    }
}

int main(int argc, char **argv)
{
    par_t p = {0};
    pair_t r = {0};
    if (argc >= 2 && (strcmp(argv[1], "run") == 0 || strcmp(argv[1], "trace") == 0)) {
        memcpy(p, NEUTRAL, sizeof(p));
        for (int a = 2; a < argc; a++) {
            char *eq = strchr(argv[a], '=');
            int i = 0;
            while (eq && i < NPAR && (strncmp(NAME[i], argv[a], (size_t)(eq - argv[a])) != 0 ||
                                      strlen(NAME[i]) != (size_t)(eq - argv[a]))) {
                i++;
            }
            if (!eq || i == NPAR) {
                fprintf(stderr, "unknown: %s\n", argv[a]);
                return 2;
            }
            p[i] = atof(eq + 1);
        }
        const bool tr = argv[1][0] == 't';
        run_case(p, &r, tr);
        if (!tr) {
            print_result(&r);
        }
        return 0;
    }
    if (argc < 4) {
        for (int i = 0; FAMILIES[i]; i++) {
            printf("%s ", FAMILIES[i]);
        }
        puts("");
        return 2;
    }
    const unsigned first = (unsigned)atoi(argv[2]), count = (unsigned)atoi(argv[3]);
    const char opt = argc > 4 ? argv[4][1] : 0;
    int nh[2] = {0}, ncaught[2] = {0}, nblind[2] = {0}, nhid[2] = {0}, nalarm = 0, nalarm3 = 0, nhead[2] = {0},
        npos[2] = {0}, n5[2] = {0}, both = 0;
    double shown[2] = {0}, total = 0, thaz[2] = {0}, dis_s = 0, worst[2] = {0};
    for (unsigned n = first; n < first + count; n++) {
        if (!make_case(argv[1], n, p)) {
            fprintf(stderr, "no such family\n");
            return 2;
        }
        run_case(p, &r, false);
        total += r.e[0].total;
        both += r.e[0].hazard > 0 && r.e[1].hazard > 0;
        for (int i = 0; i < 2; i++) {
            const res_t *e = &r.e[i];
            const bool h = e->hazard > 0.0;
            nh[i] += h;
            thaz[i] += e->hazard;
            // The case counts as caught when the check speaks for at least half of the hazard time
            ncaught[i] += h && e->caught >= 0.5 * e->hazard;
            nhid[i] += h && e->caught < 0.5 * e->hazard && e->hidden + e->caught >= 0.5 * e->hazard;
            nblind[i] += h && e->hidden + e->caught < 0.5 * e->hazard;
            nhead[i] += e->head_haz > 1.0;
            npos[i] += e->pos_haz > 1.0;
            n5[i] += e->over5 > 0.0;
            shown[i] += e->shown;
            worst[i] = fmax(worst[i], h ? e->max_err : 0.0);
        }
        const bool clean = r.e[0].hazard == 0.0;
        nalarm += clean && r.e[0].alone > 0.0;
        nalarm3 += clean && r.dis3 >= 3.0;
        dis_s += r.e[0].alone;
        const bool any = r.e[0].hazard > 0.0 || r.e[1].hazard > 0.0;
        if (any || opt == 'v') {
            printf("#%u", n);
            print_case(p);
            puts("");
            print_result(&r);
            if (any && opt == 's') {
                const int e = r.e[0].hazard > 0.0 ? 0 : 1;
                shrink(p, e, fmin(1.0, 0.33 * r.e[e].hazard));
                run_case(p, &r, false);
                printf("  SHRUNK %s:", ENG[e]->name);
                print_case(p);
                puts("");
                print_result(&r);
            }
            fflush(stdout);
        }
    }
    printf("SUM %-9s n=%u h=%.1f", argv[1], count, total / 3600.0);
    for (int i = 0; i < 2; i++) {
        printf(" | %s haz %d (%.0fs, worst %.0f) >5deg %d shown %.1f%% head %d pos %d caught %d same %d hidden %d",
               ENG[i]->name, nh[i], thaz[i], worst[i], n5[i], 100.0 * shown[i] / total, nhead[i], npos[i], ncaught[i],
               nblind[i], nhid[i]);
    }
    printf(" | bothhaz %d falsealarm %d (3s: %d) %.0fs\n", both, nalarm, nalarm3, dis_s);
    return 0;
}

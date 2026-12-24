// SPDX-License-Identifier: GPL-3.0-or-later
// Flight and sensor simulator, see simflight.h and README.md.
//
// Truth: airspeed, flight path angle, bank, angle of attack and sideslip follow smooth commands.
// The turn rate follows from the force balance (lift only, so the turn is coordinated), and the
// body rates and specific force follow from the exact derivatives of attitude and velocity.
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "simflight.h"

#define SUBSTEPS 4
#define H (1.0 / (SIM_RATE_HZ * SUBSTEPS))
#define DT (1.0 / SIM_RATE_HZ)
#define MAX_SEGS 40000 // a recorded flight has one for each second
#define GNSS_QUEUE 4

// ---------- random numbers: one stream per purpose, so that GPS on/off does not change the flight ----------

typedef struct {
    uint64_t s;
    double spare;
    bool has_spare;
} rng_t;

static uint64_t rng_u64(rng_t *r)
{
    uint64_t z = (r->s += 0x9E3779B97F4A7C15ULL);
    z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
    z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
    return z ^ (z >> 31);
}

static void rng_init(rng_t *r, unsigned scenario, unsigned seed, unsigned stream)
{
    memset(r, 0, sizeof(*r));
    r->s = ((uint64_t)seed << 24) ^ ((uint64_t)scenario << 12) ^ stream;
    r->s = rng_u64(r); // spread neighbouring seeds over the whole range
}

static double uni(rng_t *r, double lo, double hi)
{
    return lo + (hi - lo) * ((double)(rng_u64(r) >> 11) * 0x1.0p-53);
}

static double gauss(rng_t *r)
{
    if (r->has_spare) {
        r->has_spare = false;
        return r->spare;
    }
    double x = 0.0, y = 0.0, q = 0.0;
    do {
        x = uni(r, -1.0, 1.0);
        y = uni(r, -1.0, 1.0);
        q = x * x + y * y;
    } while (q >= 1.0 || q == 0.0);
    const double m = sqrt(-2.0 * log(q) / q);
    r->spare = y * m;
    r->has_spare = true;
    return x * m;
}

// Normal distribution without the extreme tail
static double typ(rng_t *r, double sigma)
{
    double g = 0.0;
    do {
        g = gauss(r);
    } while (fabs(g) > 2.0);
    return g * sigma;
}

static double sign(rng_t *r)
{
    return uni(r, 0.0, 1.0) < 0.5 ? -1.0 : 1.0;
}

// ---------- smoothing ----------

typedef struct {
    double x, v, w; // value, exact derivative, bandwidth in rad/s
} lag_t;

static void lag_step(lag_t *f, double target)
{
    const double v0 = f->v;
    f->v += H * (f->w * f->w * (target - f->x) - 2.0 * f->w * f->v);
    f->x += 0.5 * H * (v0 + f->v);
}

static double toward(double x, double target, double max_step)
{
    return x + fmin(max_step, fmax(-max_step, target - x));
}

// Correlated noise with the given standard deviation and correlation time, stepped at IMU rate
static double ou_step(rng_t *r, double x, double sigma, double tau, double dt)
{
    const double a = exp(-dt / tau);
    return a * x + sigma * sqrt(1.0 - a * a) * gauss(r);
}

// ---------- scenario script ----------

// The speed of the script is through the air in flight and over the ground on wheels. At the change the aircraft
// keeps its velocity; only the way to describe it changes.
typedef enum { WIND_KEEP = 0, WIND_ON, WIND_OFF } wind_t;

typedef struct {
    double dur;
    double v, v_rate;         // m/s, m/s2
    double bank, bank_rate;   // rad, rad/s
    double gamma, gamma_rate; // flight path angle; rad, rad/s
    double beta;              // sideslip, rad
    double cross;             // 0: coordinated, 1: the turn from bank is cancelled by side force
    double yaw_rate;          // extra turn rate (ground, hand), rad/s
    double turb;              // 1 = moderate turbulence
    double power;             // engine vibration, 0..1
    double wind;              // 1: carried along by the mean wind
    double hand;              // hand-held translation, 1 = normal
    double bump;              // short bumps in rough air, peak in g
    double calm;              // share of the usual unsteadiness that is taken away, 0..1
    double head;              // 1: bank as needed to fly against the wind, -1: with it, 0: bank as given
    wind_t shift;             // at the start of this part
} seg_t;

typedef enum { FAULT_NONE = 0, FAULT_NAN, FAULT_STUCK, FAULT_SPIKE, FAULT_GAP, FAULT_GPS, FAULT_MAG } fault_t;

struct sim {
    sim_info_t info;
    unsigned seed;
    bool gps;
    rng_t r_truth, r_imu, r_mag, r_gnss, r_fault;
    // script
    seg_t seg[MAX_SEGS];
    int nseg, iseg;
    double seg_end;
    fault_t fault;
    double t_fault;
    // truth
    uint64_t k;
    double v_cmd, bank_cmd, gamma_cmd;
    lag_t v, bank, gamma, alpha, beta, cross, yaw_rate, airborne, dv[3];
    double n_bank, n_gamma, n_alpha, n_beta, n_v, n_yaw, n_dv[3];
    double chi, chi_dot;
    double v_fly, alpha_v, wind_max; // m/s: lift-off speed, speed with 3 degrees of angle of attack, strongest wind
    double ground_pitch, wind[3];
    double wind_head;                // m/s, headwind at take-off, negative: tailwind; used by the any_ scenarios
    bool on_wind;
    double bank_lag;                 // rad/s, 0: the usual
    double iron, t_iron, iron_dur;   // gauss, s: weak disturbance of the compass, the same twice
    double t_iron2;
    double w_now[3], f_now[3];
    sim_truth_t tr;
    // IMU errors
    double gb[3], gtc[3], gmat[3][3], gsens[3];
    double ab[3], atc[3], amat[3][3], vre[3];
    double warm, warm_tau, t_amb;
    double vib_c[3], vib_s[3], vib_rc[3], vib_rs[3]; // tones as rotating vectors
    double vib_a[3][3], vib_g[3][3], power;
    double pend_dt;
    ahrs_imu_t last_imu;
    // magnetometer
    double earth[3], hard[3], soft[3][3], mag_phase;
    // GNSS
    double gnss_err[3], gnss_verr[3], latency, lever[3], first_fix, next_fix;
    bool silent_outage;
    ahrs_gnss_t queue[GNSS_QUEUE];
    double due[GNSS_QUEUE];
    int qn;
};

static double script_time(const sim_t *s)
{
    double t = 0.0;
    for (int i = 0; i < s->nseg; i++) {
        t += s->seg[i].dur;
    }
    return t;
}

static void push(sim_t *s, seg_t *c, double dur)
{
    if (s->nseg >= MAX_SEGS) {
        abort();
    }
    c->dur = dur;
    s->seg[s->nseg++] = *c;
}

static void drop(sim_t *s, double t0, double dur)
{
    s->info.drop[s->info.n_drops++] = (sim_span_t){t0, t0 + dur};
}

static seg_t ground(void)
{
    return (seg_t){.v_rate = 1.0, .bank_rate = 12.0 * SIM_DEG, .gamma_rate = 2.0 * SIM_DEG};
}

static void rest(sim_t *s, seg_t *c)
{
    rng_t *r = &s->r_truth;
    c->v = 0.0;
    c->power = uni(r, 0.0, 1.0) < 0.5 ? 0.0 : 0.25; // engine off or idling
    push(s, c, uni(r, 5.0, 30.0));
    c->power = 0.25;
}

static void taxi(sim_t *s, seg_t *c)
{
    rng_t *r = &s->r_truth;
    c->power = 0.3;
    c->v_rate = 0.8;
    for (int i = 0; i < 4; i++) {
        c->v = uni(r, 3.0, 8.0);
        c->yaw_rate = 0.0;
        push(s, c, uni(r, 10.0, 25.0));
        c->yaw_rate = sign(r) * uni(r, 8.0, 15.0) * SIM_DEG;
        push(s, c, 90.0 * SIM_DEG / fabs(c->yaw_rate));
    }
    c->yaw_rate = 0.0;
    c->v = 0.0;
    push(s, c, uni(r, 20.0, 40.0));
}

static void takeoff(sim_t *s, seg_t *c)
{
    rng_t *r = &s->r_truth;
    c->power = 1.0;
    c->v = 38.0;
    c->v_rate = uni(r, 1.6, 2.6);
    push(s, c, 32.0 / c->v_rate);
    c->gamma = 5.0 * SIM_DEG;
    c->wind = 1.0;
    push(s, c, 30.0);
    c->v = 50.0;
    c->v_rate = 0.6;
    c->gamma = 4.0 * SIM_DEG;
    push(s, c, 30.0);
    c->gamma = 0.0;
    c->power = 0.7;
    push(s, c, 30.0);
}

static void landing(sim_t *s, seg_t *c)
{
    c->bank = 0.0;
    c->wind = 0.0; // calm near the ground, so the wheels do not slide sideways
    c->power = 0.4;
    c->v = 38.0;
    c->v_rate = 0.7;
    c->gamma = -3.0 * SIM_DEG;
    push(s, c, 60.0);
    c->gamma = 0.0;
    push(s, c, 5.0);
    c->v = 0.0;
    c->v_rate = 2.8;
    push(s, c, 25.0);
    c->power = 0.25;
    push(s, c, 20.0);
}

// Bank for a given turn rate in level flight
static double bank_for(double rate_dps, double v)
{
    return atan(rate_dps * SIM_DEG * v / SIM_G);
}

static void turn(sim_t *s, seg_t *c, double bank, double dur)
{
    c->bank = bank;
    push(s, c, dur);
    c->bank = 0.0;
    push(s, c, 15.0);
}

static void sc_rest(sim_t *s, seg_t *c)
{
    c->power = 0.0;
    push(s, c, uni(&s->r_truth, 20.0, 60.0));
    c->power = 0.25;
    push(s, c, 120.0);
    s->info.t_eval = 5.0;
}

static void sc_taxi(sim_t *s, seg_t *c)
{
    rest(s, c);
    s->info.t_eval = script_time(s);
    taxi(s, c);
    taxi(s, c);
}

static void airborne(sim_t *s, seg_t *c)
{
    rest(s, c);
    takeoff(s, c);
    s->info.t_eval = script_time(s);
}

static void sc_cruise(sim_t *s, seg_t *c)
{
    airborne(s, c);
    push(s, c, 300.0);
}

static void sc_turn(sim_t *s, seg_t *c)
{
    airborne(s, c);
    turn(s, c, sign(&s->r_truth) * bank_for(3.0, c->v), uni(&s->r_truth, 180.0, 300.0));
    push(s, c, 30.0);
}

static void sc_steep(sim_t *s, seg_t *c)
{
    airborne(s, c);
    const double b = sign(&s->r_truth) * 45.0 * SIM_DEG;
    const double circle = 2.0 * SIM_PI * c->v / SIM_G; // s for 360 degrees at tan(bank) = 1
    turn(s, c, b, 2.0 * circle);
    turn(s, c, -b, 2.0 * circle);
    push(s, c, 20.0);
}

static void sc_climb(sim_t *s, seg_t *c)
{
    rest(s, c);
    s->info.t_eval = script_time(s);
    takeoff(s, c);
    c->power = 1.0;
    c->gamma = 5.0 * SIM_DEG;
    c->v = 40.0;
    push(s, c, 60.0);
    c->gamma = -4.0 * SIM_DEG;
    c->v = 65.0;
    c->v_rate = 1.0;
    push(s, c, 60.0);
    c->gamma = 0.0;
    c->v = 45.0;
    push(s, c, 40.0);
    landing(s, c);
}

static void sc_turb(sim_t *s, seg_t *c)
{
    airborne(s, c);
    c->turb = 1.0;
    push(s, c, 80.0);
    turn(s, c, sign(&s->r_truth) * bank_for(3.0, c->v), 80.0);
    c->turb = 1.7;
    push(s, c, 60.0);
}

// The aircraft settles after a bump, so the net change of speed is zero.
static void sc_bumps(sim_t *s, seg_t *c)
{
    c->bump = uni(&s->r_truth, 5.0, 8.0);
    sc_turb(s, c);
}

static void slip(sim_t *s, seg_t *c, double sgn, double dur)
{
    c->bank = sgn * uni(&s->r_truth, 8.0, 14.0) * SIM_DEG;
    c->beta = sgn * uni(&s->r_truth, 8.0, 14.0) * SIM_DEG;
    c->cross = 1.0;
    push(s, c, dur);
    c->bank = c->beta = c->cross = 0.0;
    push(s, c, 20.0);
}

static void sc_slip(sim_t *s, seg_t *c)
{
    airborne(s, c);
    const double g = sign(&s->r_truth);
    slip(s, c, g, 20.0);
    slip(s, c, -g, 45.0);
    slip(s, c, g, 60.0);
}

static void sc_mixed(sim_t *s, seg_t *c)
{
    rng_t *r = &s->r_truth;
    rest(s, c);
    s->info.t_eval = script_time(s);
    taxi(s, c);
    takeoff(s, c);
    for (int leg = 0; leg < 5; leg++) {
        c->turb = uni(r, 0.0, 0.7);
        c->v = uni(r, 45.0, 62.0);
        c->gamma = uni(r, -2.0, 4.0) * SIM_DEG;
        push(s, c, uni(r, 40.0, 70.0));
        c->gamma = 0.0;
        push(s, c, uni(r, 30.0, 90.0));
        turn(s, c, sign(r) * bank_for(3.0, c->v), uni(r, 30.0, 120.0));
        if (leg == 1 || leg == 3) {
            drop(s, script_time(s) + 5.0, leg == 1 ? 30.0 : 60.0);
        }
        turn(s, c, sign(r) * uni(r, 10.0, 30.0) * SIM_DEG, uni(r, 15.0, 60.0));
        if (leg == 2) {
            turn(s, c, 45.0 * SIM_DEG, 35.0);
            turn(s, c, -45.0 * SIM_DEG, 35.0);
            slip(s, c, sign(r), 30.0);
        }
        push(s, c, 40.0);
    }
    c->turb = 0.3;
    // holding pattern
    const double b = sign(r) * bank_for(3.0, c->v);
    for (int i = 0; i < 6; i++) {
        c->bank = b;
        push(s, c, 60.0);
        c->bank = 0.0;
        push(s, c, 60.0);
    }
    landing(s, c);
    taxi(s, c);
}

static void sc_drop_straight(sim_t *s, seg_t *c)
{
    airborne(s, c);
    const double t = script_time(s);
    push(s, c, 340.0);
    drop(s, t + 60.0, 10.0);
    drop(s, t + 130.0, 30.0);
    drop(s, t + 230.0, 60.0);
}

static void sc_drop_turn(sim_t *s, seg_t *c)
{
    airborne(s, c);
    const double t = script_time(s), b = sign(&s->r_truth) * bank_for(3.0, c->v);
    turn(s, c, b, 85.0); // the dropouts begin and end in the turn
    turn(s, c, -b, 85.0);
    turn(s, c, b, 115.0);
    drop(s, t + 60.0, 10.0);
    drop(s, t + 145.0, 30.0);
    drop(s, t + 245.0, 60.0);
}

static void sc_hand(sim_t *s, seg_t *c)
{
    rng_t *r = &s->r_truth;
    c->power = 0.0;
    push(s, c, uni(r, 5.0, 30.0));
    s->info.t_eval = script_time(s);
    c->cross = 1.0;
    for (int i = 0; i < 12; i++) {
        c->hand = 1.0;
        for (int j = 0; j < 10; j++) {
            c->bank = uni(r, -60.0, 60.0) * SIM_DEG;
            c->gamma = uni(r, -50.0, 50.0) * SIM_DEG;
            c->yaw_rate = uni(r, -60.0, 60.0) * SIM_DEG;
            c->bank_rate = uni(r, 30.0, 150.0) * SIM_DEG;
            c->gamma_rate = uni(r, 30.0, 150.0) * SIM_DEG;
            push(s, c, uni(r, 0.5, 2.5));
        }
        c->bank = c->gamma = c->yaw_rate = c->hand = 0.0; // back on the table
        push(s, c, uni(r, 2.0, 10.0));
    }
}

static void sc_airstart(sim_t *s, seg_t *c)
{
    c->v = uni(&s->r_truth, 45.0, 60.0);
    c->power = 0.7;
    c->turb = 0.3;
    c->wind = 1.0;
    if (s->seed & 1) { // power returns in a turn
        c->bank = sign(&s->r_truth) * bank_for(3.0, c->v);
        push(s, c, 60.0);
        c->bank = 0.0;
    }
    push(s, c, 90.0);
    turn(s, c, sign(&s->r_truth) * bank_for(3.0, c->v), 60.0);
    push(s, c, 60.0);
}

static void with_fault(sim_t *s, seg_t *c, fault_t f)
{
    airborne(s, c);
    c->turb = 0.3;
    push(s, c, 40.0);
    s->fault = f;
    s->t_fault = script_time(s);
    push(s, c, 2.0);
    turn(s, c, sign(&s->r_truth) * 25.0 * SIM_DEG, 40.0); // the fault meets a roll-in
    push(s, c, 100.0);
}

static void sc_ctrl(sim_t *s, seg_t *c) { with_fault(s, c, FAULT_NONE); }
static void sc_nan(sim_t *s, seg_t *c) { with_fault(s, c, FAULT_NAN); }
static void sc_stuck(sim_t *s, seg_t *c) { with_fault(s, c, FAULT_STUCK); }
static void sc_spike(sim_t *s, seg_t *c) { with_fault(s, c, FAULT_SPIKE); }
static void sc_gap(sim_t *s, seg_t *c) { with_fault(s, c, FAULT_GAP); }
static void sc_gps(sim_t *s, seg_t *c) { with_fault(s, c, FAULT_GPS); }
static void sc_mag(sim_t *s, seg_t *c) { with_fault(s, c, FAULT_MAG); }

static void phase(sim_t *s, const char *name)
{
    s->info.phase[s->info.n_phases++] = (sim_phase_t){name, script_time(s)};
}

// A light aeroplane through its whole range of speed, 0 to 300 km/h. GPS is lost for good at the phase lost.
static void low_flight(sim_t *s, seg_t *c, const char *lost)
{
    rng_t *r = &s->r_truth;
    const double kmh = 1.0 / 3.6, lift = uni(r, 50.0, 60.0) * kmh;
    s->v_fly = lift;
    s->alpha_v = 26.0;
    s->wind_max = 7.0;
    phase(s, "stand");
    rest(s, c);
    phase(s, "taxi");
    taxi(s, c);
    phase(s, "run");
    c->power = 1.0;
    c->v = lift + 2.0;
    c->v_rate = uni(r, 1.0, 2.0);
    push(s, c, lift / c->v_rate + 1.0);
    phase(s, "lift-off");
    c->gamma = 5.0 * SIM_DEG;
    c->wind = 1.0;
    c->v = uni(r, 68.0, 80.0) * kmh;
    c->v_rate = 0.5;
    push(s, c, 20.0);
    phase(s, "climb");
    c->turb = uni(r, 0.0, 0.7);
    push(s, c, 60.0);
    turn(s, c, sign(r) * bank_for(3.0, c->v), 60.0);
    phase(s, "slow turns");
    c->gamma = 0.0;
    c->power = 0.6;
    const double way = sign(r);
    turn(s, c, way * bank_for(3.0, c->v), 180.0);
    turn(s, c, -way * bank_for(6.0, c->v), 90.0);
    phase(s, "long turn");
    c->v = 180.0 * kmh;
    c->v_rate = 1.0;
    push(s, c, 45.0);
    turn(s, c, sign(r) * bank_for(3.0, c->v), 240.0);
    phase(s, "300 km/h");
    c->power = 1.0;
    c->v = 300.0 * kmh;
    push(s, c, 75.0);
    turn(s, c, sign(r) * bank_for(3.0, c->v), 120.0);
    phase(s, "approach");
    c->power = 0.3;
    c->gamma = -3.0 * SIM_DEG;
    c->v = lift + 4.0;
    push(s, c, 90.0);
    phase(s, "landing");
    c->turb = 0.0;
    c->gamma = 0.0;
    c->wind = 0.0;
    c->v = lift - 1.0;
    push(s, c, 8.0);
    c->v = 0.0;
    c->v_rate = 2.0;
    push(s, c, 15.0);
    phase(s, "stop");
    push(s, c, 30.0);
    for (int i = 0; i < s->info.n_phases && lost; i++) {
        if (strcmp(s->info.phase[i].name, lost) == 0) {
            const double t = s->info.phase[i].t0 + (strcmp(lost, "run") == 0 ? 3.0 : 20.0);
            drop(s, t, script_time(s) + 1.0 - t);
        }
    }
}

// Never above 85 km/h: slower than a filter for faster aeroplanes takes for flying
static void sc_low_only(sim_t *s, seg_t *c)
{
    rng_t *r = &s->r_truth;
    const double kmh = 1.0 / 3.6, lift = 50.0 * kmh, way = sign(r);
    s->v_fly = lift;
    s->alpha_v = 26.0;
    s->wind_max = 8.0;
    phase(s, "ground");
    rest(s, c);
    taxi(s, c);
    phase(s, "climb");
    c->power = 1.0;
    c->v = uni(r, 65.0, 78.0) * kmh;
    c->v_rate = 1.5;
    push(s, c, lift / c->v_rate + 1.0);
    c->gamma = 4.0 * SIM_DEG;
    c->wind = 1.0;
    push(s, c, 90.0);
    phase(s, "straight");
    c->gamma = 0.0;
    c->power = 0.6;
    push(s, c, 180.0);
    phase(s, "long turn");
    turn(s, c, way * bank_for(4.0, c->v), 240.0);
    phase(s, "steep turn");
    turn(s, c, -way * 35.0 * SIM_DEG, 60.0);
    phase(s, "smooth glide");
    c->gamma = -3.0 * SIM_DEG;
    c->power = 0.0;
    push(s, c, 150.0);
    phase(s, "turn after");
    c->gamma = 0.0;
    c->power = 0.6;
    turn(s, c, way * bank_for(4.0, c->v), 120.0);
    phase(s, "landing");
    c->power = 0.2;
    c->gamma = -3.0 * SIM_DEG;
    c->wind = 0.0;
    push(s, c, 20.0);
    c->gamma = 0.0;
    push(s, c, 5.0);
    c->v = 0.0;
    c->v_rate = 2.0;
    push(s, c, 40.0);
}

// ---------- any aircraft: the lift-off speed is drawn from 40 to 130 km/h and nobody tells the filter ----------

// Tilt without turning, as when a wing is lifted, dropped or held
static void wing(sim_t *s, seg_t *c, double bank_deg, double rate_dps, double hold)
{
    c->bank_rate = rate_dps * SIM_DEG;
    c->bank = bank_deg * SIM_DEG;
    push(s, c, hold);
}

static void any_ground(sim_t *s, seg_t *c, double side)
{
    rng_t *r = &s->r_truth;
    c->power = 0.0;
    c->cross = 1.0; // no turn from bank while the wheel is on the ground
    c->bank = side * uni(r, 5.0, 20.0) * SIM_DEG;
    phase(s, "still wing low");
    push(s, c, 150.0);
    wing(s, c, -side * uni(r, 5.0, 20.0), 20.0, 150.0);
    phase(s, "wing moved");
    for (int i = 0; i < 6; i++) {
        wing(s, c, 0.0, i & 1 ? 60.0 : 3.0, 12.0);
        wing(s, c, (i & 2 ? side : -side) * uni(r, 8.0, 20.0), i & 1 ? 60.0 : 3.0, uni(r, 8.0, 15.0));
    }
    phase(s, "turned on ground");
    for (int i = 0; i < 6; i++) { // turned by hand with a wing low, now and then with the wing moving too
        c->yaw_rate = (i & 1 ? 1.0 : -1.0) * side * uni(r, 5.0, 20.0) * SIM_DEG;
        wing(s, c, (i & 2 ? -side : side) * uni(r, 5.0, 15.0), 10.0, uni(r, 5.0, 14.0));
        c->yaw_rate = 0.0;
        push(s, c, uni(r, 3.0, 10.0));
    }
    wing(s, c, side * uni(r, 5.0, 20.0), 15.0, uni(r, 20.0, 60.0));
}

static void any_start(sim_t *s, seg_t *c, double lift, bool winch)
{
    rng_t *r = &s->r_truth;
    phase(s, "start");
    c->power = 0.15; // rumble of the wheel
    if (s->wind_head > 0.0) {
        c->shift = WIND_ON;
        c->v = s->wind_head;
        push(s, c, 0.5);
        c->shift = WIND_KEEP;
    }
    const double run = s->wind_head > 0.0 ? lift - s->wind_head : lift - s->wind_head * 1.0;
    c->v = s->wind_head > 0.0 ? lift + 1.5 : run + 1.5;
    c->v_rate = winch ? uni(r, 6.0, 9.0) : uni(r, 0.8, 2.0);
    const double raise = fmin(3.0, 0.3 * run / c->v_rate);
    push(s, c, raise); // the wing is still low at first
    wing(s, c, 0.0, 25.0, fmax(1.0, run / c->v_rate + 1.5 - raise));
    c->cross = 0.0;
    c->power = 0.0;
    if (s->wind_head <= 0.0) {
        c->shift = WIND_ON;
        c->v = lift + 1.5;
        push(s, c, 0.5);
        c->shift = WIND_KEEP;
    }
    c->bank_rate = 12.0 * SIM_DEG;
    phase(s, winch ? "winch climb" : "tow climb");
    if (winch) {
        c->v = 1.45 * lift;
        c->v_rate = 4.0;
        c->gamma = 12.0 * SIM_DEG;
        c->gamma_rate = 6.0 * SIM_DEG;
        push(s, c, 2.5);
        c->v_rate = 1.0;
        c->gamma = uni(r, 35.0, 45.0) * SIM_DEG;
        c->gamma_rate = 9.0 * SIM_DEG;
        push(s, c, uni(r, 25.0, 35.0));
        c->gamma = -8.0 * SIM_DEG; // over the top, near zero g for a moment
        c->gamma_rate = 11.0 * SIM_DEG;
        push(s, c, 8.0);
    } else {
        c->v = 1.4 * lift;
        c->v_rate = 0.5;
        c->gamma = uni(r, 3.0, 6.0) * SIM_DEG;
        c->turb = uni(r, 0.2, 0.6);
        push(s, c, 60.0);
        c->bank = sign(r) * uni(r, 15.0, 25.0) * SIM_DEG;
        push(s, c, 30.0);
        c->bank = 0.0;
        push(s, c, 30.0);
    }
    c->gamma_rate = 2.0 * SIM_DEG;
}

static void any_flight(sim_t *s, seg_t *c, bool winch, const char *lost, const char *iron)
{
    rng_t *r = &s->r_truth;
    const double kmh = 1.0 / 3.6, lift = uni(r, 40.0, 130.0) * kmh, side = sign(r);
    s->v_fly = lift;
    s->alpha_v = 1.7 * lift;
    s->bank_lag = 10.0;
    // Mostly so strong a headwind that the speed over the ground is below 40 km/h, else a light tailwind
    const double strong = fmin(20.0, 1.35 * lift - uni(r, 2.0, 9.0));
    s->wind_head = uni(r, 0.0, 1.0) < 0.75 ? fmin(strong, 0.8 * lift) : -uni(r, 0.5, 4.0);
    any_ground(s, c, side);
    any_start(s, c, lift, winch);
    phase(s, "calm glide");
    c->gamma = -2.0 * SIM_DEG;
    c->turb = 0.0;
    c->calm = 0.9;
    c->v = 1.35 * lift;
    push(s, c, 150.0);
    phase(s, "circling");
    c->calm = 0.0;
    c->turb = uni(r, 0.2, 0.8);
    c->gamma = 2.0 * SIM_DEG;
    turn(s, c, side * uni(r, 25.0, 42.0) * SIM_DEG, 300.0);
    turn(s, c, -side * uni(r, 25.0, 42.0) * SIM_DEG, 120.0);
    phase(s, "against wind");
    c->gamma = -1.5 * SIM_DEG;
    c->turb = 0.2;
    c->head = 1.0;
    push(s, c, 90.0);
    c->head = 0.0;
    turn(s, c, side * 20.0 * SIM_DEG, 12.0); // curves with little speed over the ground
    turn(s, c, -side * 25.0 * SIM_DEG, 22.0);
    turn(s, c, side * 20.0 * SIM_DEG, 12.0);
    c->head = 1.0;
    push(s, c, 45.0);
    phase(s, "with wind");
    c->head = -1.0;
    push(s, c, 75.0);
    phase(s, "fast");
    c->head = 0.0;
    c->v = fmin(300.0 * kmh, 2.5 * lift);
    c->v_rate = 1.0;
    push(s, c, 60.0);
    turn(s, c, side * 30.0 * SIM_DEG, 60.0);
    phase(s, "approach");
    c->v = 1.25 * lift;
    c->head = 1.0;
    c->gamma = -3.0 * SIM_DEG;
    push(s, c, 100.0);
    c->gamma = 0.0;
    c->turb = 0.0;
    c->calm = 0.9;
    c->v = lift + 0.5;
    push(s, c, 15.0);
    phase(s, "landing");
    c->head = 0.0;
    c->calm = 0.0;
    c->cross = 1.0;
    c->shift = WIND_OFF;
    c->power = 0.15;
    c->v = 0.0;
    c->v_rate = uni(r, 1.5, 3.0);
    const double roll = (lift - s->wind_head) / c->v_rate;
    push(s, c, roll);
    c->shift = WIND_KEEP;
    wing(s, c, side * uni(r, 8.0, 20.0), 40.0, 4.0); // the wing falls as it stops
    c->power = 0.0;
    push(s, c, 20.0);
    phase(s, "after landing");
    push(s, c, 60.0);
    wing(s, c, 0.0, 20.0, 10.0);
    c->yaw_rate = side * 12.0 * SIM_DEG;
    push(s, c, 10.0);
    c->yaw_rate = 0.0;
    wing(s, c, -side * 15.0, 40.0, 60.0);
    for (int i = 0; i < s->info.n_phases; i++) {
        const sim_phase_t *p = &s->info.phase[i];
        if (lost && strcmp(lost, "late") == 0 && strcmp(p->name, "calm glide") == 0) {
            drop(s, 0.0, p->t0 + 75.0); // nothing before that
        }
        if (lost && strcmp(p->name, lost) == 0) {
            const double t = p->t0 + (strcmp(lost, "start") == 0 ? 2.0 : 30.0);
            drop(s, t, script_time(s) + 1.0 - t);
        }
    }
    if (iron) { // a car, a winch or a steel door beside the wing, and once more in flight
        s->iron = uni(r, 0.05, 0.15);
        s->iron_dur = 60.0;
        s->t_iron = 200.0;
        s->t_iron2 = script_time(s) * 0.55;
    }
}

static void sc_any_tow(sim_t *s, seg_t *c) { any_flight(s, c, false, NULL, NULL); }
static void sc_any_winch(sim_t *s, seg_t *c) { any_flight(s, c, true, NULL, NULL); }
static void sc_any_tow_run(sim_t *s, seg_t *c) { any_flight(s, c, false, "start", NULL); }
static void sc_any_winch_run(sim_t *s, seg_t *c) { any_flight(s, c, true, "start", NULL); }
static void sc_any_circle(sim_t *s, seg_t *c) { any_flight(s, c, false, "circling", NULL); }
static void sc_any_wind(sim_t *s, seg_t *c) { any_flight(s, c, true, "against wind", NULL); }
static void sc_any_late(sim_t *s, seg_t *c) { any_flight(s, c, false, "late", NULL); }
static void sc_any_iron(sim_t *s, seg_t *c) { any_flight(s, c, false, NULL, "iron"); }
static void sc_any_iron_lost(sim_t *s, seg_t *c) { any_flight(s, c, true, "start", "iron"); }

static void sc_low(sim_t *s, seg_t *c) { low_flight(s, c, NULL); }
static void sc_low_run(sim_t *s, seg_t *c) { low_flight(s, c, "run"); }
static void sc_low_slow(sim_t *s, seg_t *c) { low_flight(s, c, "slow turns"); }
static void sc_low_turn(sim_t *s, seg_t *c) { low_flight(s, c, "long turn"); }

// A real flight, prepared by igc.py: one line for each second, with airspeed in m/s, bank and climb angle in degrees.
// Only what the pilot did is real. The sensors, the wind and the small motions are made up as always.
static void log_flight(sim_t *s, seg_t *c, bool lost)
{
    const char *path = getenv("AHS_LOG");
    FILE *f = path ? fopen(path, "r") : NULL;
    double v = 0.0, bank = 0.0, gamma = 0.0;
    char line[80] = {0};
    if (!f || !fgets(line, sizeof(line), f) || sscanf(line, "%lf %lf %lf", &v, &bank, &gamma) != 3) {
        fputs("AHS_LOG must name a file made by igc.py\n", stderr);
        exit(1);
    }
    s->v_fly = 0.8 * v;
    s->alpha_v = 1.3 * v;
    s->bank_lag = 6.0;
    phase(s, "start");
    push(s, c, 90.0);
    c->v = v;
    c->v_rate = 2.0;
    push(s, c, v / c->v_rate);
    c->wind = 1.0;
    c->v_rate = 4.0;
    c->bank_rate = 25.0 * SIM_DEG;
    c->gamma_rate = 6.0 * SIM_DEG;
    c->turb = 0.3;
    c->calm = 0.3;
    push(s, c, 20.0);
    static const char *const PART[] = {"hour 1", "hour 2", "hour 3", "hour 4", "hour 5", "hour 6", "hour 7", "hour 8"};
    int n = 0;
    do {
        if (n % 3600 == 0 && n / 3600 < 8) {
            phase(s, PART[n / 3600]);
        }
        c->v = v;
        c->bank = bank * SIM_DEG;
        c->gamma = gamma * SIM_DEG;
        push(s, c, 1.0);
        n++;
    } while (fgets(line, sizeof(line), f) && sscanf(line, "%lf %lf %lf", &v, &bank, &gamma) == 3);
    (void)fclose(f); // it was only read
    if (lost) {
        const double t = 0.3 * script_time(s);
        drop(s, t, script_time(s));
    }
}

static void sc_log(sim_t *s, seg_t *c) { log_flight(s, c, false); }
static void sc_log_lost(sim_t *s, seg_t *c) { log_flight(s, c, true); }

static const struct {
    const char *name, *text;
    void (*build)(sim_t *, seg_t *);
    bool with, without; // GPS
} SCENARIOS[] = {
    {"mixed", "whole flight, 30+ min, with dropouts of 30 and 60 s", sc_mixed, true, true},
    {"rest", "standing still, engine off then idling", sc_rest, true, true},
    {"taxi", "taxi with turns and stops", sc_taxi, true, true},
    {"cruise", "straight cruise 5 min", sc_cruise, true, true},
    {"turn", "standard-rate turn held 3-5 min", sc_turn, true, true},
    {"steep", "45 degree steep 360s, both ways", sc_steep, true, true},
    {"climb", "take-off, climb, descent, landing, braking", sc_climb, true, true},
    {"turb", "turbulence, straight and turning", sc_turb, true, true},
    {"slip", "steady side slips of 20-60 s", sc_slip, true, true},
    {"drop_str", "dropouts of 10/30/60 s, straight", sc_drop_straight, true, false},
    {"drop_turn", "dropouts of 10/30/60 s in turns", sc_drop_turn, true, false},
    {"hand", "hand-held on the bench", sc_hand, true, true},
    {"airstart", "power-up in flight, odd seeds in a turn", sc_airstart, true, true},
    {"bad_none", "the flight of all bad_ scenarios without a fault, for comparison", sc_ctrl, true, true},
    {"bad_nan", "NaN in all sensors", sc_nan, true, true},
    {"bad_stuck", "IMU frozen for 10 s during a roll-in", sc_stuck, true, true},
    {"bad_spike", "20 full-scale one-sample spikes", sc_spike, true, true},
    {"bad_gap", "missing IMU samples, 20 ms to 1 s", sc_gap, true, true},
    {"bad_gps", "GPS jump (even seeds) or slow pull-off (odd)", sc_gps, true, false},
    {"bad_mag", "0.5 gauss disturbance for 30 s", sc_mag, true, true},
    {"low_full", "slow aeroplane, lift-off at 50-60 km/h, then up to 300 km/h, landing", sc_low, true, true},
    {"low_run", "the same, GPS lost in the take-off run", sc_low_run, true, false},
    {"low_slow", "the same, GPS lost in slow turns", sc_low_slow, true, false},
    {"low_turn", "the same, GPS lost in a long turn at 180 km/h", sc_low_turn, true, false},
    {"low_only", "slow aeroplane that never flies faster than 85 km/h", sc_low_only, true, true},
    {"any_tow", "lift-off anywhere in 40-130 km/h: wing low, tow, circling, wind, landing", sc_any_tow, true, true},
    {"any_winch", "the same with a winch launch", sc_any_winch, true, true},
    {"any_t_run", "tow, GPS lost in the take-off run", sc_any_tow_run, true, false},
    {"any_w_run", "winch, GPS lost in the take-off run", sc_any_winch_run, true, false},
    {"any_circle", "tow, GPS lost while circling", sc_any_circle, true, false},
    {"any_wind", "winch, GPS lost against a strong wind", sc_any_wind, true, false},
    {"any_late", "tow, GPS gives its first position in a straight glide", sc_any_late, true, false},
    {"any_iron", "tow, compass disturbed on the ground and in flight", sc_any_iron, true, true},
    {"any_i_run", "winch, compass disturbed twice, GPS lost in the take-off run", sc_any_iron_lost, true, false},
    {"bumps", "turbulence with bumps of 5 to 8 g every 15 s", sc_bumps, false, true},
    {"any_log", "a recorded flight, see igc.py", sc_log, true, true},
    {"any_log_lost", "the same, GPS lost after a third of it", sc_log_lost, true, false},
};

int sim_scenario_count(void)
{
    return (int)(sizeof(SCENARIOS) / sizeof(SCENARIOS[0]));
}

const char *sim_scenario_name(int i)
{
    return SCENARIOS[i].name;
}

const char *sim_scenario_text(int i)
{
    return SCENARIOS[i].text;
}

bool sim_scenario_uses_gps(int i, bool gps)
{
    return gps ? SCENARIOS[i].with : SCENARIOS[i].without;
}

// ---------- truth ----------

static double target_alpha(const sim_t *s)
{
    if (s->v.x < s->v_fly - (s->v_fly < 30.0 ? 1.0 : 6.0)) {
        return s->ground_pitch; // standing on its wheels, or in the hand
    }
    const double a = 3.0 * SIM_DEG * (s->alpha_v * s->alpha_v) / (s->v.x * s->v.x * cos(s->bank.x));
    return fmin(a, 12.0 * SIM_DEG);
}

// Lift balance: V cos(gamma) chi' = L sin(bank); V gamma' + g cos(gamma) = L cos(bank)
static double course_rate(const sim_t *s)
{
    const double v = s->v.x, cg = cos(s->gamma.x);
    if (v < 1.0) {
        return s->yaw_rate.x;
    }
    return s->yaw_rate.x + (1.0 - s->cross.x) * tan(s->bank.x) * (v * s->gamma.v + SIM_G * cg) / (v * cg);
}

// Attitude, body rates, specific force and velocity at this instant, from the smooth variables
static void kinematics(sim_t *s, double w[3], double f[3])
{
    const double cb = cos(s->bank.x), sb = sin(s->bank.x);
    const double cg = cos(s->gamma.x), sg = sin(s->gamma.x);
    const double cx = cos(s->chi), sx = sin(s->chi);
    const double ca = cos(s->alpha.x), sa = sin(s->alpha.x);
    const double ce = cos(s->beta.x), se = sin(s->beta.x);
    const double v = s->v.x;

    // Flight path axes (x along the velocity through the air, banked) to NED
    const double p[3][3] = {
        {cg * cx, sb * sg * cx - cb * sx, cb * sg * cx + sb * sx},
        {cg * sx, sb * sg * sx + cb * cx, cb * sg * sx - sb * cx},
        {-sg, sb * cg, cb * cg},
    };
    const double wp[3] = {
        s->bank.v - s->chi_dot * sg,
        s->gamma.v * cb + s->chi_dot * sb * cg,
        -s->gamma.v * sb + s->chi_dot * cb * cg,
    };
    // Body axes to flight path axes: sideslip about z, then angle of attack about y
    const double b[3][3] = {
        {ce * ca, se, ce * sa},
        {-se * ca, ce, -se * sa},
        {-sa, 0.0, ca},
    };
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            s->tr.r[i][j] = p[i][0] * b[0][j] + p[i][1] * b[1][j] + p[i][2] * b[2][j];
        }
    }
    const double wz = wp[2] - s->beta.v;
    for (int j = 0; j < 3; j++) {
        w[j] = b[0][j] * wp[0] + b[1][j] * wp[1] + b[2][j] * wz;
    }
    w[1] += s->alpha.v;

    const double u[3] = {cg * cx, cg * sx, -sg};
    const double ud[3] = {
        -s->gamma.v * sg * cx - s->chi_dot * cg * sx,
        -s->gamma.v * sg * sx + s->chi_dot * cg * cx,
        -s->gamma.v * cg,
    };
    double a[3] = {0};
    for (int i = 0; i < 3; i++) {
        s->tr.vel[i] = v * u[i] + s->dv[i].x + s->wind[i] * s->airborne.x;
        a[i] = s->v.v * u[i] + v * ud[i] + s->dv[i].v + s->wind[i] * s->airborne.v;
    }
    a[2] -= SIM_G;
    for (int j = 0; j < 3; j++) {
        f[j] = (s->tr.r[0][j] * a[0] + s->tr.r[1][j] * a[1] + s->tr.r[2][j] * a[2]) / SIM_G;
    }
}

static void move(sim_t *s, const double v0[3], const double v1[3])
{
    const double A = 6378137.0, E2 = 6.69437999014e-3;
    const double sl = sin(s->tr.lat), q = 1.0 - E2 * sl * sl;
    const double rn = A / sqrt(q), rm = rn * (1.0 - E2) / q;
    s->tr.lat += 0.5 * H * (v0[0] + v1[0]) / (rm + s->tr.alt);
    s->tr.lon += 0.5 * H * (v0[1] + v1[1]) / ((rn + s->tr.alt) * cos(s->tr.lat));
    s->tr.alt -= 0.5 * H * (v0[2] + v1[2]);
}

// From speed over the ground to speed through the air, or back. The rest across the nose is a skid that ends quickly.
static void wind_shift(sim_t *s, wind_t to)
{
    if (to == WIND_KEEP || s->wind_head == 0.0) {
        return;
    }
    if (to == WIND_ON) { // before this the wind had no effect: let it blow along the runway
        s->wind[0] = -s->wind_head * cos(s->chi);
        s->wind[1] = -s->wind_head * sin(s->chi);
    }
    const double cx = cos(s->chi), sx = sin(s->chi), way = to == WIND_ON ? -1.0 : 1.0;
    const double along = way * (s->wind[0] * cx + s->wind[1] * sx);
    s->v.x += along;
    s->v_cmd = s->v.x;
    s->airborne = (lag_t){to == WIND_ON ? 1.0 : 0.0, 0.0, s->airborne.w};
    s->dv[0].x += way * s->wind[0] - along * cx;
    s->dv[1].x += way * s->wind[1] - along * sx;
}

static void truth_step(sim_t *s, double t)
{
    while (s->iseg + 1 < s->nseg && t >= s->seg_end) {
        s->iseg++;
        s->seg_end += s->seg[s->iseg].dur;
        wind_shift(s, s->seg[s->iseg].shift);
        s->on_wind = s->seg[s->iseg].shift == WIND_ON || (s->on_wind && s->seg[s->iseg].shift != WIND_OFF);
        kinematics(s, s->w_now, s->f_now);
    }
    const seg_t *c = &s->seg[s->iseg];
    rng_t *r = &s->r_truth;

    // Pilot and air are never perfectly steady. Gusts move the aircraft and disturb its attitude.
    const bool air = s->v.x > s->v_fly;
    const double steady = 1.0 - c->calm;
    const double g = air ? c->turb : 0.0;
    s->n_bank = ou_step(r, s->n_bank, 1.0, 1.5 + 2.0 * (g < 0.5), DT);
    s->n_gamma = ou_step(r, s->n_gamma, 1.0, 4.0, DT);
    s->n_alpha = ou_step(r, s->n_alpha, 1.0, 1.0, DT);
    s->n_beta = ou_step(r, s->n_beta, 1.0, 1.0, DT);
    s->n_v = ou_step(r, s->n_v, 1.0, 15.0, DT);
    s->n_yaw = ou_step(r, s->n_yaw, 1.0, 3.0, DT);
    for (int i = 0; i < 3; i++) {
        s->n_dv[i] = ou_step(r, s->n_dv[i], 1.0, c->hand > 0.0 ? 0.3 : 1.5, DT);
    }
    const double bank_n = air ? steady * (0.7 + 4.0 * g) * SIM_DEG * s->n_bank : 0.0;
    const double gamma_n = air ? steady * (0.3 + 0.7 * g) * SIM_DEG * s->n_gamma : 0.0;
    const double alpha_n = 1.0 * g * SIM_DEG * s->n_alpha;
    const double beta_n = (air ? steady * (0.3 + 2.0 * g) : 0.0) * SIM_DEG * s->n_beta;
    const double v_n = air ? steady * 0.8 * s->n_v : 0.0;                 // m/s
    const double yaw_n = air ? steady * 0.25 * SIM_DEG * s->n_yaw : 0.0; // imperfect coordination
    const double dv_n[3] = {0.35 * g, 0.35 * g, 1.2 * g};

    double w0[3] = {0}, f0[3] = {0}, v0[3] = {0}, ws[3] = {0}, fs[3] = {0};
    for (int k = 0; k < SUBSTEPS; k++) {
        memcpy(w0, s->w_now, sizeof(w0));
        memcpy(f0, s->f_now, sizeof(f0));
        memcpy(v0, s->tr.vel, sizeof(v0));
        const double chi_dot0 = s->chi_dot;
        s->v_cmd = toward(s->v_cmd, c->v, c->v_rate * H);
        double bank = c->bank;
        if (c->head != 0.0) {
            const double to = atan2(-s->wind[1], -s->wind[0]) + (c->head < 0.0 ? SIM_PI : 0.0);
            bank = fmin(25.0 * SIM_DEG, fmax(-25.0 * SIM_DEG, 1.2 * remainder(to - s->chi, 2.0 * SIM_PI)));
        }
        s->bank_cmd = toward(s->bank_cmd, bank, c->bank_rate * H);
        s->gamma_cmd = toward(s->gamma_cmd, c->gamma, c->gamma_rate * H);
        lag_step(&s->v, s->v_cmd + v_n);
        lag_step(&s->airborne, s->wind_head != 0.0 ? (double)s->on_wind : c->wind);
        lag_step(&s->bank, s->bank_cmd + bank_n);
        lag_step(&s->gamma, s->gamma_cmd + gamma_n);
        lag_step(&s->alpha, target_alpha(s) + alpha_n);
        lag_step(&s->beta, c->beta + beta_n);
        lag_step(&s->cross, c->cross);
        lag_step(&s->yaw_rate, c->yaw_rate + yaw_n);
        for (int i = 0; i < 3; i++) {
            lag_step(&s->dv[i], (dv_n[i] + 0.12 * c->hand) * s->n_dv[i]);
        }
        s->chi_dot = course_rate(s);
        s->chi += 0.5 * H * (chi_dot0 + s->chi_dot);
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
    s->tr.wind[0] = s->wind[0];
    s->tr.wind[1] = s->wind[1];
    s->tr.windy = s->airborne.x;
    s->tr.roll = atan2(s->tr.r[2][1], s->tr.r[2][2]);
    s->tr.pitch = -asin(fmin(1.0, fmax(-1.0, s->tr.r[2][0])));
    s->tr.yaw = atan2(s->tr.r[1][0], s->tr.r[0][0]);
}

// ---------- sensors ----------

static float quantise(double x, double step, double limit)
{
    x = fmin(limit, fmax(-limit, x));
    return (float)(step * floor(x / step + 0.5));
}

// Small misalignment (rad) and scale error around the unit matrix
static void error_matrix(rng_t *r, double m[3][3], double scale, double angle)
{
    for (int i = 0; i < 3; i++) {
        for (int j = 0; j < 3; j++) {
            m[i][j] = i == j ? 1.0 + typ(r, scale) : typ(r, angle);
        }
    }
}

static void imu_sample(sim_t *s, double t, ahrs_imu_t *m)
{
    rng_t *r = &s->r_imu;
    const double rise = s->warm * (1.0 - exp(-t / s->warm_tau));
    s->power = toward(s->power, s->seg[s->iseg].power, 0.5 * DT);

    // Engine tones, averaged over the sample like the motion itself. What is left is aliased.
    double tone[3] = {0};
    for (int k = 0; k < SUBSTEPS; k++) {
        for (int i = 0; i < 3; i++) {
            const double c = s->vib_c[i], q = s->vib_s[i];
            s->vib_c[i] = c * s->vib_rc[i] - q * s->vib_rs[i];
            s->vib_s[i] = c * s->vib_rs[i] + q * s->vib_rc[i];
            tone[i] += s->vib_s[i] / SUBSTEPS;
        }
    }
    double w[3] = {0}, f[3] = {0};
    for (int j = 0; j < 3; j++) {
        w[j] = s->tr.w[j];
        f[j] = s->tr.f[j];
        for (int i = 0; i < 3; i++) {
            w[j] += s->power * s->vib_g[i][j] * tone[i];
            f[j] += s->power * s->vib_a[i][j] * tone[i];
        }
    }
    const double bump = s->seg[s->iseg].bump;
    if (bump > 0.0) { // up and down in turn, every 15 s
        const double len = 0.3, settle = 1.5, u = fmod(t, 15.0), up = fmod(t, 30.0) < 15.0 ? -1.0 : 1.0;
        double b = 0.0;
        if (u < len) {
            b = bump * sin(SIM_PI * u / len);
        } else if (u < len + settle) {
            b = -bump * len / settle * sin(SIM_PI * (u - len) / settle);
        }
        f[2] += up * b;
        f[1] += 0.2 * b;
    }
    const double gn = 3.8e-3 * SIM_DEG * sqrt(0.5 * SIM_RATE_HZ), an = 110e-6 * sqrt(0.5 * SIM_RATE_HZ);
    m->dt = (float)DT;
    for (int i = 0; i < 3; i++) {
        s->gb[i] += 0.001 * SIM_DEG * sqrt(DT) * gauss(r); // slow bias random walk
        s->ab[i] += 5e-6 * sqrt(DT) * gauss(r);
        double x = s->gb[i] + s->gtc[i] * rise + s->gsens[i] * s->tr.f[i] + gn * gauss(r);
        double y = s->ab[i] + s->atc[i] * rise + s->vre[i] * s->power * s->power + an * gauss(r);
        for (int j = 0; j < 3; j++) {
            x += s->gmat[i][j] * w[j];
            y += s->amat[i][j] * f[j];
        }
        m->gyro[i] = quantise(x, 0.0175 * SIM_DEG, 500.0 * SIM_DEG);
        m->acc[i] = quantise(y, 0.000488, 16.0);
    }
    m->temp_c = (float)(s->t_amb + rise + 0.05 * gauss(r));
    m->acc_calibrated = s->info.acc_calibrated;
}

static bool in_drop(const sim_t *s, double t)
{
    for (int i = 0; i < s->info.n_drops; i++) {
        if (t >= s->info.drop[i].t0 && t < s->info.drop[i].t1) {
            return true;
        }
    }
    return false;
}

static void gnss_measure(sim_t *s, double t, ahrs_gnss_t *m)
{
    rng_t *r = &s->r_gnss;
    memset(m, 0, sizeof(*m));
    m->age_s = (float)(s->latency + uni(r, -0.01, 0.01));
    double pos[3] = {0}, vel[3] = {0};
    // Antenna away from the IMU: position and velocity differ when the aircraft rotates
    const double *l = s->lever, *w = s->tr.w;
    const double c[3] = {w[1] * l[2] - w[2] * l[1], w[2] * l[0] - w[0] * l[2], w[0] * l[1] - w[1] * l[0]};
    for (int i = 0; i < 3; i++) {
        s->gnss_err[i] = ou_step(r, s->gnss_err[i], i < 2 ? 0.55 : 1.2, 60.0, 0.2);
        s->gnss_verr[i] = ou_step(r, s->gnss_verr[i], i < 2 ? 0.03 : 0.05, 1.0, 0.2);
        pos[i] = s->gnss_err[i] + 0.1 * gauss(r);
        vel[i] = s->tr.vel[i] + s->gnss_verr[i] + (i < 2 ? 0.04 : 0.06) * gauss(r);
        for (int j = 0; j < 3; j++) {
            pos[i] += s->tr.r[i][j] * l[j];
            vel[i] += s->tr.r[i][j] * c[j];
        }
    }
    if (t < s->first_fix || in_drop(s, t)) {
        m->pos_sigma_m = 999.0f;
        m->vel_sigma_mps = 99.0f;
        return;
    }
    if (s->fault == FAULT_GPS && t >= s->t_fault) {
        const double x = t - s->t_fault;
        if (s->seed & 1) {
            const double pull = fmin(x, 40.0); // slow pull-off: velocity and position agree
            pos[1] += 0.125 * pull * pull;
            vel[1] += x < 40.0 ? 0.25 * x : 0.0;
        } else if (x < 20.0) {
            pos[0] += 500.0;
        }
    }
    m->valid = true;
    m->lat_deg = (s->tr.lat + pos[0] / 6371000.0) / SIM_DEG;
    m->lon_deg = (s->tr.lon + pos[1] / (6371000.0 * cos(s->tr.lat))) / SIM_DEG;
    m->alt_m = (float)(s->tr.alt - pos[2]);
    for (int i = 0; i < 3; i++) {
        m->vel_ned[i] = (float)vel[i];
    }
    m->pos_sigma_m = (float)uni(r, 0.7, 1.1);
    m->vel_sigma_mps = (float)uni(r, 0.05, 0.08);
}

static void imu_faults(sim_t *s, double t, sim_sample_t *o)
{
    const double x = t - s->t_fault;
    const uint64_t n = (uint64_t)(x * SIM_RATE_HZ + 0.5);
    switch (s->fault) {
    case FAULT_NAN: // single samples, then a burst of 50
        if (x >= 0.0 && x < 20.0 && (n % 1000 == 500 || (n >= 4100 && n < 4150))) {
            for (int i = 0; i < 3; i++) {
                *(n % 2000 < 1000 ? &o->imu.gyro[i] : &o->imu.acc[i]) = NAN;
            }
        }
        break;
    case FAULT_STUCK:
        if (x >= 0.0 && x < 10.0) {
            o->imu = s->last_imu;
        }
        break;
    case FAULT_SPIKE:
        if (x >= 0.0 && x < 20.0 && n % 417 == 200) {
            const int axis = (int)(rng_u64(&s->r_fault) % 3);
            const bool acc = rng_u64(&s->r_fault) & 1;
            *(acc ? &o->imu.acc[axis] : &o->imu.gyro[axis]) =
                (float)(sign(&s->r_fault) * (acc ? 16.0 : 500.0 * SIM_DEG));
        }
        break;
    case FAULT_GAP: {
        static const double AT[] = {0.5, 2.5, 6.0, 10.0, 43.5, 60.0}, LEN[] = {0.02, 0.1, 0.3, 1.0, 0.5, 1.0};
        for (int i = 0; i < 6; i++) {
            if (x >= AT[i] && x < AT[i] + LEN[i]) {
                o->has_imu = false;
            }
        }
        break;
    }
    default:
        break;
    }
    // A missing sample shows up as a longer dt on the next one
    s->pend_dt += DT;
    if (o->has_imu) {
        o->imu.dt = (float)s->pend_dt;
        s->pend_dt = 0.0;
        s->last_imu = o->imu;
    }
}

bool sim_step(sim_t *s, sim_sample_t *o)
{
    s->k++;
    const double t = (double)s->k * DT;
    if (t > s->info.t_end) {
        return false;
    }
    truth_step(s, t);
    memset(o, 0, sizeof(*o));
    o->t = t;
    o->truth = s->tr;

    o->has_imu = true;
    imu_sample(s, t, &o->imu);
    imu_faults(s, t, o);

    const double x = t - s->t_fault;
    s->mag_phase += 80.0 * DT;
    if (s->mag_phase >= 1.0) {
        s->mag_phase -= 1.0;
        o->has_mag = true;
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
        if (s->fault == FAULT_MAG && x >= 0.0 && x < 30.0) {
            e[0] += 0.3 * sin(0.4 * x);
            e[1] += 0.4;
        }
        const double y = t < s->t_iron2 ? t - s->t_iron : t - s->t_iron2;
        if (s->iron > 0.0 && y >= 0.0 && y < s->iron_dur) { // comes and goes in five seconds
            const double level = s->iron * fmin(1.0, fmin(y, s->iron_dur - y) / 5.0);
            e[0] += 0.5 * level;
            e[1] += level;
        }
        for (int i = 0; i < 3; i++) {
            o->mag.field[i] = quantise(e[i], 1.0 / 6842.0, 4.0);
        }
        if (s->fault == FAULT_NAN && x >= 5.0 && x < 5.1) {
            o->mag.field[0] = o->mag.field[1] = o->mag.field[2] = NAN;
        }
    }

    if (s->gps && t >= s->next_fix) {
        s->next_fix += 0.2;
        ahrs_gnss_t m = {0};
        gnss_measure(s, t, &m);
        if (s->fault == FAULT_NAN && x >= 7.0 && x < 7.5) {
            m.vel_ned[0] = NAN;
            m.lat_deg = (double)NAN;
        }
        if ((m.valid || !s->silent_outage) && s->qn < GNSS_QUEUE) {
            s->queue[s->qn] = m;
            s->due[s->qn++] = t + (double)m.age_s;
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

// ---------- setup ----------

sim_t *sim_open(int scenario, unsigned seed, bool gps)
{
    sim_t *s = calloc(1, sizeof(*s));
    if (!s) {
        abort();
    }
    s->seed = seed;
    s->gps = gps;
    // All bad_ scenarios share one flight and one set of sensors, so only the fault differs. So do all low_ and any_
    const char *name = SCENARIOS[scenario].name;
    const unsigned id = strncmp(name, "bad_", 4) == 0 ? 99u : strncmp(name, "low_", 4) == 0   ? 98u
                        : strncmp(name, "any_", 4) == 0 ? 97u
                                                        : (unsigned)scenario;
    rng_init(&s->r_truth, id, seed, 1);
    rng_init(&s->r_imu, id, seed, 2);
    rng_init(&s->r_mag, id, seed, 3);
    rng_init(&s->r_gnss, id, seed, 4);
    rng_init(&s->r_fault, id, seed, 5);
    // Four consecutive seeds cover every combination of calibrated and uncalibrated sensors
    s->info.acc_calibrated = (seed & 1) == 0;
    s->info.mag_calibrated = (seed & 2) == 0;

    s->v_fly = 36.0;
    s->alpha_v = 50.0;
    s->wind_max = 12.0;
    seg_t c = ground();
    SCENARIOS[scenario].build(s, &c);
    s->info.t_end = script_time(s);
    s->seg_end = s->seg[0].dur;

    rng_t *r = &s->r_truth;
    const seg_t *c0 = &s->seg[0];
    s->ground_pitch = uni(r, 0.0, 8.0) * SIM_DEG;
    const bool hand = strcmp(SCENARIOS[scenario].name, "hand") == 0;
    s->v = (lag_t){c0->v, 0.0, 2.0};
    s->bank = (lag_t){c0->bank, 0.0, hand ? 10.0 : s->bank_lag > 0.0 ? s->bank_lag : 4.0};
    s->gamma = (lag_t){c0->gamma, 0.0, hand ? 10.0 : 2.0};
    s->alpha = (lag_t){0.0, 0.0, 2.0};
    s->alpha.x = target_alpha(s);
    s->beta = (lag_t){c0->beta, 0.0, 1.5};
    s->cross = (lag_t){c0->cross, 0.0, 1.5};
    s->yaw_rate = (lag_t){c0->yaw_rate, 0.0, hand ? 8.0 : 1.5};
    for (int i = 0; i < 3; i++) {
        s->dv[i] = (lag_t){0.0, 0.0, 6.0};
    }
    s->airborne = (lag_t){c0->wind, 0.0, 0.12};
    const double wind = uni(r, 0.0, s->wind_max), from = uni(r, 0.0, 2.0 * SIM_PI);
    s->wind[0] = wind * cos(from);
    s->wind[1] = wind * sin(from);
    s->v_cmd = c0->v;
    s->bank_cmd = c0->bank;
    s->gamma_cmd = c0->gamma;
    s->chi = uni(r, -SIM_PI, SIM_PI);
    s->tr.lat = uni(r, 55.0, 62.0) * SIM_DEG;
    s->tr.lon = uni(r, 10.0, 20.0) * SIM_DEG;
    s->tr.alt = uni(r, 20.0, 200.0);
    s->chi_dot = course_rate(s);
    kinematics(s, s->w_now, s->f_now);

    r = &s->r_imu;
    s->t_amb = uni(r, 5.0, 28.0);
    s->warm = uni(r, 5.0, 20.0);
    s->warm_tau = uni(r, 300.0, 900.0);
    error_matrix(r, s->gmat, 0.01, 0.5 * SIM_DEG);
    error_matrix(r, s->amat, s->info.acc_calibrated ? 0.002 : 0.01, 0.5 * SIM_DEG);
    s->power = c0->power;
    // Propeller tones: fundamental, a neighbour and the second harmonic
    const double f1 = uni(r, 40.0, 60.0), tones[3] = {f1, uni(r, 60.0, 90.0), 2.0 * f1};
    const double level = uni(r, 0.1, 0.3);
    double total = 0.0;
    for (int i = 0; i < 3; i++) {
        const double ph = uni(r, 0.0, 2.0 * SIM_PI), step = 2.0 * SIM_PI * tones[i] * H;
        s->vib_c[i] = cos(ph);
        s->vib_s[i] = sin(ph);
        s->vib_rc[i] = cos(step);
        s->vib_rs[i] = sin(step);
        for (int j = 0; j < 3; j++) {
            s->vib_a[i][j] = level * uni(r, 0.2, 1.0) * (i == 0 ? 1.0 : 0.5) * sign(r);
            s->vib_g[i][j] = uni(r, 0.1, 0.8) * SIM_DEG * sign(r);
            total += 0.5 * s->vib_a[i][j] * s->vib_a[i][j];
        }
    }
    for (int i = 0; i < 3; i++) {
        s->gb[i] = typ(r, 1.0 * SIM_DEG);
        s->gtc[i] = typ(r, 0.010 * SIM_DEG);
        s->gsens[i] = typ(r, 0.05 * SIM_DEG);
        s->ab[i] = typ(r, s->info.acc_calibrated ? 0.003 : 0.020);
        s->atc[i] = typ(r, 0.0001);
        s->vre[i] = typ(r, 0.02) * total; // rectification: offset grows with vibration power
    }

    r = &s->r_mag;
    s->earth[0] = 0.16; // north and down, no declination
    s->earth[2] = 0.48;
    double n = 0.0;
    for (int i = 0; i < 3; i++) {
        s->hard[i] = gauss(r);
        n += s->hard[i] * s->hard[i];
    }
    for (int i = 0; i < 3; i++) {
        s->hard[i] *= (s->info.mag_calibrated ? 0.006 : 0.4) / sqrt(n);
    }
    error_matrix(r, s->soft, s->info.mag_calibrated ? 0.01 : 0.08, s->info.mag_calibrated ? 0.01 : 0.05);

    r = &s->r_gnss;
    s->latency = uni(r, 0.09, 0.14);
    s->silent_outage = uni(r, 0.0, 1.0) < 0.5; // no messages, or messages marked invalid
    s->first_fix = uni(r, 0.0, 1.0) < 0.5 ? 0.0 : uni(r, 2.0, 25.0);
    s->next_fix = uni(r, 0.0, 0.2);
    for (int i = 0; i < 3; i++) {
        s->lever[i] = uni(r, -0.7, 0.7);
        s->gnss_err[i] = (i < 2 ? 0.55 : 1.2) * gauss(r);
    }
    return s;
}

const sim_info_t *sim_info(const sim_t *s)
{
    return &s->info;
}

void sim_close(sim_t *s)
{
    free(s);
}

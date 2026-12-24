// SPDX-License-Identifier: GPL-3.0-or-later
// Development aid: internal state of the robust engine during one simulated run.
// dbg SCENARIO SEED GPS EVERY_S [T0 T1]
#include <stdio.h>
#include <stdlib.h>

#include "simflight.h"

#include "../../components/nav_core/engine_robust.c"

int main(int argc, char **argv)
{
    int sc = 0;
    while (argc > 4 && sc < sim_scenario_count() && strcmp(sim_scenario_name(sc), argv[1]) != 0) {
        sc++;
    }
    if (argc <= 4 || sc == sim_scenario_count()) {
        return 2;
    }
    const double every = atof(argv[4]), t0 = argc > 5 ? atof(argv[5]) : 0, t1 = argc > 6 ? atof(argv[6]) : 1e9;
    sim_t *sim = sim_open(sc, (unsigned)atoi(argv[2]), atoi(argv[3]) != 0);
    static rob_t s;
    robust_init(&s);
    sim_sample_t m = {0};
    double next = t0;
    puts("     t mode   roll  pitch  e_roll e_ptch   sigf  sigr  sacc | tas    v   sigv | "
         "turn  sigb(mdps) resf  resr side | yawerr sigyaw m_ok msig | offx offy mg  bias");
    while (sim_step(sim, &m)) {
        if (m.has_imu) {
            robust_imu(&s, &m.imu);
        }
        if (m.has_mag) {
            robust_mag(&s, &m.mag);
        }
        if (m.has_gnss) {
            robust_gnss(&s, &m.gnss);
        }
        if (m.t >= next && m.t < t1) {
            next = m.t + every;
            ahrs_output_t o = {0};
            robust_get(&s, &o);
            const float *q = o.q;
            const float roll = atan2f(2 * (q[2] * q[3] + q[0] * q[1]), 1 - 2 * (q[1] * q[1] + q[2] * q[2])) / DEG;
            const float pitch = asinf(clampf(2 * (q[0] * q[2] - q[1] * q[3]), -1, 1)) / DEG;
            const float yaw = atan2f(2 * (q[1] * q[2] + q[0] * q[3]), 1 - 2 * (q[2] * q[2] + q[3] * q[3])) / DEG;
            const double d = 180.0 / SIM_PI;
            printf("%6.1f %d %7.1f %6.1f %7.2f %6.2f %6.2f %5.2f %5.2f |%5.1f %5.1f %5.1f |"
                   "%5.2f %5.0f %6.3f %6.3f %5.1f |"
                   "%6.1f %6.1f %d %5.3f |%4.0f %4.0f | %.3f %.3f %.3f\n",
                   m.t, s.mode, m.truth.roll * d, m.truth.pitch * d, (double)roll - m.truth.roll * d,
                   (double)pitch - m.truth.pitch * d, (double)(sqrtf(s.pf) / DEG), (double)(sqrtf(s.pr) / DEG),
                   (double)(s.sig_acc / DEG), m.truth.airspeed, (double)s.v, (double)sqrtf(s.pv),
                   (double)(s.turn / DEG),
                   (double)(1e3f * s.sig_b / DEG), (double)s.res_f, (double)s.res_r, (double)s.side,
                   remainder((double)yaw - m.truth.yaw * d, 360.0), (double)(s.sig_yaw / DEG), s.m_ok, (double)s.m_sig,
                   (double)(1e3f * s.acc_off[0]), (double)(1e3f * s.acc_off[1]), (double)(s.bias[0] / DEG),
                   (double)(s.bias[1] / DEG), (double)(s.bias[2] / DEG));
        }
    }
    sim_close(sim);
    return 0;
}

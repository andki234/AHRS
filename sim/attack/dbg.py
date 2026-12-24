# SPDX-License-Identifier: GPL-3.0-or-later
"""Build attack.exe with a changed copy of an engine, the original stays untouched.
Usage: python sim/attack/dbg.py OUT_NAME PATCH [PATCH ...]    PATCH: name of an entry below"""
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path.insert(0, str(ROOT / "sim"))
import hostcc  # noqa: E402  the path is set above

# (engine, old text, new text); every old text must occur exactly once
PATCHES = {
    # print each time the filter believes it stands still
    "log_rest": [("eskf", "    cov_predict(s);\n    if (stands) {\n",
                  '    cov_predict(s);\n    fprintf(stderr, "t=%.1f %s silent=%d still=%d d2=%.1f v=%.1f,%.1f ah=%.4f '
                  'tilt=%.2f moved=%d\\n", (double)s->run_t, stands ? "STANDS" : "zero rate only", silent, still, '
                  '(double)d2, (double)s->v[0], (double)s->v[1], (double)sqrtf(ah), (double)(sqrtf(tilt_var(s)) / DEG), '
                  's->moved);\n    if (stands) {\n'),
                 ("eskf", "#include <math.h>\n", "#include <math.h>\n#include <stdio.h>\n")],
    # ---- trial fixes ----
    # once moved and without GPS: ten seconds of quiet, and the horizon must agree also for a silent sensor
    "e_rest": [("eskf", "    if (s->quiet_n < 2) {\n", "    if (s->quiet_n < (s->moved && !gps ? 20u : 2u)) {\n"),
               ("eskf", "level = silent || gps || ah <", "level = gps || ah <")],
    # without GPS: 20 s of equal readings before the first attitude
    "e_align": [("eskf", "const bool rest = silent || gps_rest || s->still;",
                 "const bool rest = gps_rest || (s->still && s->still_n >= 40);")],
    "r_align": [("robust", "(s->settled && first ? 15 : 3)", "(s->settled && first ? 15 : first && !gps_fresh(s) ? 20 : 3)")],
    "e_align10": [("eskf", "const bool rest = silent || gps_rest || s->still;",
                   "const bool rest = gps_rest || (s->still && s->still_n >= 20);")],
    # the other sensors notice that the IMU has stopped
    "e_watch": [("eskf", "    bool airborne;\n", "    bool airborne;\n    int unseen;\n"),
                ("eskf", "    s->bad_dt = 0;\n", "    s->bad_dt = 0;\n    s->unseen = 0;\n"),
                ("eskf", "    s->m_same = memcmp", "    if (++s->unseen > 150) {\n        fault(s);\n    }\n    s->m_same = memcmp"),
                ("eskf", "    const bool same = m->lat_deg", "    s->unseen += 10;\n    if (s->unseen > 150) {\n        fault(s);"
                 "\n    }\n    const bool same = m->lat_deg")],
    # the same, but hidden after a quarter of a second already
    "e_watch2": [("eskf", "s->phase == PH_FAULT || s->bad_t > 0.1f", "s->phase == PH_FAULT || s->bad_t > 0.1f || s->unseen > 20")],
    # a repeated GPS fix is not a measurement
    "r_frozen": [("robust", "    check_position(s, m, s->fix_age);\n",
                  "    if (m->lat_deg == s->fix.lat_deg && m->lon_deg == s->fix.lon_deg && gps_speed(s) > 0.5f &&\n"
                  "        memcmp(m->vel_ned, s->fix.vel_ned, sizeof(m->vel_ned)) == 0) {\n        return;\n    }\n"
                  "    check_position(s, m, s->fix_age);\n")],
    "r_noaccoff": [("robust", "s->acc_off[1] = clampf(s->acc_off[1] + 0.02f * dt * rr", "s->acc_off[1] = clampf(0.0f * rr")],
    "r_nobias": [("robust", "level_step(s, r, res, dt, bias_share(s, k, sig) * dt);",
                  "level_step(s, r, res, dt, (s->settled && fabsf(w) > 1.5f * DEG ? 0.1f : 1.0f) * bias_share(s, k, sig) * dt);")],
    # aligned without GPS in what was an acceleration: more than 1 g then, and less when it ends. Start again.
    # Only for a calibrated accelerometer: with an offset it hides good attitudes and realigns in the hand.
    "e_drop": [("eskf", "    bool airborne;\n", "    bool airborne;\n    float al_load;                // |f| at an alignment without GPS, g; 0 = confirmed\n"
                        "    int al_low;\n"),
               ("eskf", "    s->settling = false;\n    s->have_bg = true;\n}", "    s->settling = false;\n    s->have_bg = true;\n"
                        "    s->al_load = gps_rest || mag < 1.005f ? 0.0f : mag;\n    s->al_low = 0;\n}"),
               ("eskf", "    const bool still = still_block(s, gm, am, gs, as);\n    const bool silent",
                        "    if (gps || s->run_t > 25.0f) {\n        s->al_load = 0.0f;\n    }\n"
                        "    s->al_low = s->al_load > 0.0f && norm3(am) < s->al_load - 0.006f ? s->al_low + 1 : 0;\n"
                        "    if (s->al_low >= 2) {\n        s->phase = PH_ALIGN;\n        s->have_bg = false;\n"
                        "        s->still_n = 0;\n        s->win.n = s->half.n = 0;\n        s->mo_on = false;\n        return;\n    }\n"
                        "    const bool still = still_block(s, gm, am, gs, as);\n    const bool silent")],
    "r_drop": [("robust", "    // Steady braking or a take-off run is just as quiet",
                "    if (s->running && s->settled && s->mode != AHRS_FAIL && s->run_time < 25.0f && !gps_fresh(s) &&\n"
                "        s->load0 > 1.005f && norm3(a) < s->load0 - 0.006f) {\n        s->running = s->settled = false;\n        s->still = 0;\n"
                "        update_mode(s);\n        return;\n    }\n"
                "    // Steady braking or a take-off run is just as quiet"),
               ("robust", "static void rest_window(rob_t *s)\n", "static void update_mode(rob_t *s);\n\nstatic void rest_window(rob_t *s)\n")],
    # gyro scale error makes the azimuth drift in long turns
    "e_scale": [("eskf", "    s->yoff_var += sq(0.02f * DEG) * interval + s->P[BG][BG] * sq(interval);\n",
                 "    s->yoff_var += sq(0.02f * DEG) * interval + s->P[BG][BG] * sq(interval);\n"
                 "    s->yoff_var = sq(sqrtf(s->yoff_var) + 0.007f * s->rate * interval);\n")],
    "r_range": [("robust", "norm3(m->vel_ned) > 200.0f) {", "norm3(m->vel_ned) > 200.0f ||\n"
                 "        fabs(m->lat_deg) > 89.0 || fabs(m->lon_deg) > 360.0) {")],
    # velocity error that a smoothing receiver makes in a manoeuvre
    "e_lag": [("eskf", "norm3(s->f_lp) * 0.02f;", "sqrtf(sq(df[0]) + sq(df[1]) + sq(df[2])) / fmaxf(age, 0.05f) * 0.3f;"),
              ("eskf", "0.1f * sq(acc)", "sq(acc)")],
}


def main(out, names):
    work = ROOT / "sim/out/attack" / out
    work.mkdir(parents=True, exist_ok=True)
    # The patches belong to the engines of round 1; the good ones are part of the engines since round 2
    src = {e: subprocess.run(["git", "show", f"engines-round1:components/nav_core/engine_{e}.c"], cwd=ROOT, check=True,
                             capture_output=True, encoding="utf-8").stdout for e in ("eskf", "robust")}
    for n in names:
        for engine, old, new in PATCHES[n]:
            if src[engine].count(old) != 1:
                sys.exit(f"{n}: text found {src[engine].count(old)} times")
            src[engine] = src[engine].replace(old, new)
    files = []
    for e, text in src.items():
        files.append(str(work / f"engine_{e}.c"))
        pathlib.Path(files[-1]).write_text(text, encoding="utf-8", newline="\n")
    sys.exit(hostcc.build(work / "attack.exe", [str(ROOT / "sim/attack/attack.c"), *files]))


if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2:])

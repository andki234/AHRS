# SPDX-License-Identifier: GPL-3.0-or-later
"""Unit tests of the plain C code on the PC, and the USB packets of the C code against display/ahrs_link.py.
Usage: .venv/Scripts/python test/host/run.py"""
import pathlib
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[2]
sys.path[:0] = [str(ROOT / "sim"), str(ROOT / "display")]
import ahrs_link as link  # noqa: E402  the path is set above
import hostcc  # noqa: E402  the path is set above

CALIB = link.Calib(1, 1, (0.02, -0.01, 0.03), (1.01, 0.99, 1.0), (0.4, -0.2, 0.1), (1, 0.1, 0, 0.1, 1, 0, 0, 0, 1))


def check_packets(exe):
    """Texts that say what is wrong."""
    decoder = link.Decoder()
    out = subprocess.run([exe, "frames"], capture_output=True, check=True).stdout
    got = {type(p).__name__: p for p in decoder.feed(out)}
    if decoder.bad or set(got) != {"Att", "Raw", "Health", "Mag", "Calib", "Gnss", "Nav"}:
        return [f"decoded only {sorted(got)}, {decoder.bad} refused"]
    att, raw, health, mag = got["Att"], got["Raw"], got["Health"], got["Mag"]
    gnss, nav = got["Gnss"], got["Nav"]
    checks = {
        "Att": (att.t, att.mode, att.roll, att.pitch, att.yaw, att.turn, att.heading_sigma, att.gyro_yaw)
        == (5, 1, 10, -5, 90, 3, 4, 77),
        "Raw": (raw.first, raw.samples) == (7, [(1, 0, 3, 4, 5, -6)]),
        "Health": (health.samples, health.rate_hz, health.restarts, health.vibration_g) == (1000, 417, 3, 0.25),
        "Mag": (mag.ok, mag.calibrated, mag.z) == (1, 1, -0.5),
        "Gnss": (gnss.usable, gnss.satellites, gnss.lat, gnss.lon, gnss.alt, gnss.sacc, gnss.age)
        == (1, 21, 58.5, -16.25, 32, 0.25, 0.125),
        "Nav": (nav.valid, nav.lat, nav.lon, nav.alt, nav.down, nav.sigma, nav.air_valid, nav.wind_north, nav.wind_east,
                nav.airspeed) == (1, 58.5, -16.25, 900, -2, 3, 1, 5, -4, 48),
        "Calib": link.pack_calib(got["Calib"]) == link.pack_calib(CALIB),
    }
    sent = link.encode(link.SET_CALIB, link.pack_calib(CALIB))
    checks["calibration from the PC"] = subprocess.run([exe, "calib"], input=sent, check=False).returncode == 0
    return [f"wrong contents: {name}" for name, ok in checks.items() if not ok]


def check_engine():
    """Tests that reach into the engine: its derivatives, and gaps in the data."""
    exe = ROOT / "sim/out/test/dev.exe"
    if hostcc.build(exe, [str(ROOT / "sim/dev_eskf/dev.c"), str(ROOT / "sim/simflight.c"), "-Wno-double-promotion"]):
        return ["sim/dev_eskf/dev.c does not build"]
    return [f"engine test {name}" for name in ("jac", "gap") if subprocess.run([exe, name], check=False).returncode]


def main():
    parts = [ROOT / "components" / c for c in ("nav_core", "link", "calib")]
    sources = [*parts[0].glob("*.c"), parts[1] / "link.c", parts[2] / "calib.c",
               *(ROOT / "test/cases").glob("*.c"), ROOT / "components/gnss_ubx/ubx.c", ROOT / "test/host/main.c"]
    includes = [a
                for p in (parts[1] / "include", parts[2] / "include", ROOT / "components/gnss_ubx/include",
                          ROOT / "test/cases") for a in ("-I", str(p))]
    exe = ROOT / "sim/out/test/host.exe"
    if hostcc.build(exe, [*map(str, sources), *includes]):
        sys.exit("build failed")
    failed = subprocess.run([exe], check=False).returncode != 0
    wrong = check_packets(exe) + check_engine()
    print("\n".join(wrong) or "packets: C and Python agree, engine tests ok")
    sys.exit("FAILED" if failed or wrong else 0)


if __name__ == "__main__":
    main()

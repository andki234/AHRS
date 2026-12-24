# SPDX-License-Identifier: GPL-3.0-or-later
"""Compile the proven engines and the ideal filter for sim/run.py --bench. Objects are kept in sim/out/bench_obj/.

Not run by itself: "sim/run.py --bench" calls build()."""
import concurrent.futures
import hashlib
import pathlib
import subprocess
import sys

HERE = pathlib.Path(__file__).resolve().parent
ROOT = HERE.parent.parent
TP = HERE / "third_party"
PX4 = TP / "px4/src"
EKF = PX4 / "modules/ekf2/EKF"
COMMON = ["-target", "x86_64-windows-gnu", "-O2", "-fno-sanitize=undefined",
          "-I", str(ROOT / "components/nav_core/include"), "-I", str(ROOT / "sim"), "-I", str(HERE)]
VQF_FLAGS = ["-std=c++17", "-Wall", "-Wextra", "-I", str(TP / "vqf")]
# PX4's own default choice of features (Kconfig) except the auxiliary global position, which needs its message bus
PX4_FEATURES = ("AIRSPEED AUXVEL BAROMETER BARO_COMPENSATION DRAG_FUSION EXTERNAL_VISION GNSS GNSS_YAW GRAVITY_FUSION "
                "MAGNETOMETER OPTICAL_FLOW RANGE_FINDER RANGING_BEACON SIDESLIP TERRAIN WIND").split()
PX4_FLAGS = ["-std=c++17", "-w", "-DMODULE_NAME=\"ekf2\"", *(f"-DCONFIG_EKF2_{f}=1" for f in PX4_FEATURES),
             *(x for d in (HERE / "shim_px4", PX4 / "lib/matrix", PX4, PX4 / "lib", EKF, EKF / "python",
                           PX4 / "modules/ekf2") for x in ("-I", str(d)))]

AP = TP / "ardupilot/libraries"
# EKFGSF_yaw is renamed because PX4 has a class of the same name
AP_FLAGS = ["-std=gnu++17", "-w", "-DEKFGSF_yaw=AP_EKFGSF_yaw", "-DAPM_BUILD_DIRECTORY=APM_BUILD_ArduPlane",
            "-I", str(HERE / "shim_ap"), "-I", str(AP), "-I", str(AP / "AP_NavEKF3"),
            "-include", "AP_Common/AP_Common.h"]


def jobs():
    yield TP / "vqf/vqf.cpp", VQF_FLAGS
    yield HERE / "bench_vqf.cpp", VQF_FLAGS
    for f in sorted(EKF.rglob("*.cpp")):
        yield f, PX4_FLAGS
    for f in ("lib/geo/geo.cpp", "lib/lat_lon_alt/lat_lon_alt.cpp", "lib/atmosphere/atmosphere.cpp"):
        yield PX4 / f, PX4_FLAGS
    yield HERE / "shim_px4/world_magnetic_model.cpp", PX4_FLAGS
    yield HERE / "bench_px4.cpp", PX4_FLAGS
    for f in (*sorted((AP / "AP_NavEKF3").glob("*.cpp")), *sorted((AP / "AP_NavEKF").glob("*.cpp"))):
        yield f, AP_FLAGS
    for f in ("AP_Math", "vector2", "vector3", "matrix3", "quaternion", "matrixN", "matrix_alg", "location",
              "location_double"):
        yield AP / f"AP_Math/{f}.cpp", AP_FLAGS
    yield AP / "AP_Common/Location.cpp", AP_FLAGS
    yield HERE / "bench_ekf3.cpp", AP_FLAGS


def build(extra=()):
    """Object files for the link, or None."""
    heads = [p for p in (*HERE.rglob("*.h"), *HERE.rglob("*.hpp"), *(ROOT / "sim").glob("*.h"),
                         *(ROOT / "components/nav_core/include").glob("*.h"), pathlib.Path(__file__))]
    newest = max(p.stat().st_mtime for p in heads)
    tag = hashlib.sha1(" ".join(extra).encode()).hexdigest()[:6]
    out = ROOT / "sim/out/bench_obj" / tag
    out.mkdir(parents=True, exist_ok=True)

    def one(job):
        src, flags = job
        obj = out / (hashlib.sha1(str(src).encode()).hexdigest()[:6] + "_" + src.stem + ".o")
        if obj.exists() and obj.stat().st_mtime > max(newest, src.stat().st_mtime):
            return obj, 0
        kind = "c++" if src.suffix == ".cpp" else "cc"
        r = subprocess.run([sys.executable, "-m", "ziglang", kind, "-c", str(src), "-o", str(obj),
                            *COMMON, *flags, *extra], check=False)  # the caller looks at the return code
        return obj, r.returncode

    with concurrent.futures.ThreadPoolExecutor(8) as pool:
        done = list(pool.map(one, jobs()))
    return None if any(code for _, code in done) else [str(o) for o, _ in done]


if __name__ == "__main__":
    sys.exit(build(sys.argv[1:]) is None)

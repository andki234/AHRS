# Third-party source for the bench

Unmodified copies from the official GitHub repositories, only the files that are needed. Nothing here is
part of the firmware; it is built only by `sim/run.py --bench`.

| Folder | Project | Version, commit | Licence |
|---|---|---|---|
| `vqf/` | github.com/dlaidig/vqf | v2.1.2, 86ba56bdd3158b9b05f9f9fe5596866ba326438c | MIT, `vqf/MIT.txt` |
| `px4/` | github.com/PX4/PX4-Autopilot (EKF2 and the libraries it uses) | v1.18.0, 935addf1d6bec6e955b155494a52e7eb4b750eb3 | BSD-3-Clause, `px4/LICENSE` |
| `ardupilot/` | github.com/ArduPilot/ardupilot (AP_NavEKF3, AP_NavEKF, parts of AP_Math and AP_Common) | Plane-4.7.3, d9c5097c3d8333435712ffed86bca8ce00c4bb46 | GPL-3.0-or-later, `ardupilot/COPYING.txt` |

The replacements for the flight-controller environment are our own files in `../shim_px4/` and `../shim_ap/`.

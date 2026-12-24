<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# AHRS simulator and judge

Runs every engine that implements `ahrs_engine_t` on the same simulated flights and compares it with the truth.
**A simulator is not flight proof.** Good numbers here mean that an engine is worth testing on the board and in a car.

## Run

```
.venv/Scripts/python sim/run.py --quick              all engines, 4 seeds, some seconds
.venv/Scripts/python sim/run.py --only eskf --quick  one engine and the baseline, own folder sim/out/eskf/
.venv/Scripts/python sim/run.py                      full run, 12 seeds
.venv/Scripts/python sim/run.py --final              full run with other seeds
.venv/Scripts/python sim/run.py --selftest           check of the simulator itself
sim/out/all/judge.exe --scenario turn --engine baseline --seed 3 --csv > trace.csv
```

```
.venv/Scripts/python sim/phases.py [any|low]         whole flights, the largest errors in each part
.venv/Scripts/python sim/display_heading.py          the heading on the screen in the same flights
.venv/Scripts/python sim/igc.py FILE.igc             real glider flights from a flight recorder, simulated sensors
.venv/Scripts/python sim/air.py                      the wind and the airspeed that the filter works out
```

`phases.py any` has aircraft that lift off anywhere from 40 to 130 km/h: a low wing at rest and at the start, tow and
winch, circling, still air, strong wind, landing. No engine is told which. `--bench` runs the engines of `bench/`.
Recorder files name the pilot: do not add them to the project.

`--scenario`, `--engine`, `--seed`, `--gps 0|1`, `--seeds N`, `--jobs N` limit a run; `--list` shows the scenarios.
Every run also writes `results.csv` (one line per flight and engine) in the output folder.

**Engine authors: do not look at `--final` while tuning.** Its seeds are only worth something if they are unseen.

A new engine `X` needs `engine_X.c` (and `engine_X_part.c` if it is large) and an entry under `#ifdef HAVE_X` in `judge.c`. Files in `nav_core` that do not
start with `engine_` are linked into every build.

## Folders

| Folder | Contents |
|---|---|
| `attack/` | Search for flights that fool the engines; `regress.py` repeats the ones found; `fuzz.c` feeds garbage |
| `bench/` | Comparison with PX4, ArduPilot, VQF and an ideal filter |
| `dev_eskf/`, `dev_robust/` | Tests and traces that reach into one engine; `test/host/run.py` runs two of them |

## Reading the table

| Column | Meaning |
|---|---|
| tilt error | Angle between true and estimated "down" while attitude is shown: RMS, mean of the 95 % values of the runs, worst value |
| sigma mean | The engine's own `tilt_sigma_deg` |
| > 3 sg % | Time with tilt error above 3 sigma. No sigma counts as 100 % |
| hazard | Seconds with more than 5 deg error while attitude is shown and sigma is below a third of the error, or missing |
| shown % | Time with attitude shown (mode neither ALIGN nor FAIL) |
| heading | Time marked valid; mean 95 % error with calibrated and with uncalibrated magnetometer; time above 3 sigma |

`-` means no data. Read error and hazard together with "shown": hiding the attitude avoids both. A large sigma avoids
the hazard too, so look at "sigma mean" as well. The RMS is pooled over runs and the 95 % value is not, so RMS can be
larger. Errors count from the start of the named manoeuvre, not from power-up (`climb`, `mixed`: from the end of the
first standstill; `airstart`: from power-up).

Even seeds have a calibrated accelerometer (3 mg left), odd seeds the data sheet offset (20 mg, about 1 deg of tilt
that nobody can see at rest). Seeds with bit 1 clear have a calibrated magnetometer, the others 0.4 gauss offset.
Engines are not told.

## Modelled

- Motion: airspeed, flight path angle, bank, angle of attack and sideslip follow smooth commands. The turn rate follows
  from the force balance; rates and specific force come from exact derivatives at 1668 Hz, averaged to 417 Hz samples.
  Position moves over the WGS-84 ellipsoid. The self-test integrates the ideal IMU data separately and compares.
- A steady wind of 0-12 m/s in flight (faded in after lift-off and out on approach), so track is not heading. Speed,
  bank and coordination wander a little, as with a real pilot. Turbulence.
- Bumps of 5 to 8 g for 0.3 s (`bumps`), in the accelerometer only: the true path does not follow, so without GPS.
- LSM6DSOX: noise, offset, bias random walk, drift with warm-up, scale, misalignment, quantisation, saturation, engine
  tones with aliasing, rectification, gyro sensitivity to acceleration.
- LIS3MDL at 80 Hz: hard and soft iron, noise. In `any_iron` a car, winch or door (0.05 to 0.15 gauss) comes and goes.
- In `any_` a headwind of up to 80 % of the lift-off speed, so that the speed over the ground can be below 40 km/h.
- GPS at 5 Hz: slowly drifting position error, velocity noise, 80-150 ms latency given in `age_s`, late first fix,
  antenna up to 0.7 m per axis away from the IMU (engines are not told), dropouts with silence or with invalid messages.
- Faults: NaN, frozen IMU, spikes, missing samples, GPS jump and slow pull-off, magnetic disturbance.
  The slow pull-off cannot be recognised in principle; look at what it does to the attitude.
  `bad_none` is the same flight without a fault.

## Not modelled

- Earth rotation, transport rate, Coriolis, and the change of gravity with place.
- Magnetic declination (zero here), and changes of the mean wind in flight.
- Real aerodynamics, stalls, spins, aerobatics, flexible structure, landing shocks and rough ground.
- Vibration is three fixed tones with varying strength. A real engine changes speed and has broadband noise.
- GPS multipath in steps, outliers, wrong `age_s`, bad `pos_sigma_m`; GPS velocity errors are mostly random.
- Magnetic fields from aircraft currents, and temperature effects beyond a straight line.
- Timing jitter, sensor filter delay, and processor load. PC speed says nothing about the ESP32-S3.
- The size of g-sensitivity, rectification, bias random walk and turbulence is assumed, not measured.

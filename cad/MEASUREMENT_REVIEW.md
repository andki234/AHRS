<!-- SPDX-License-Identifier: GPL-3.0-or-later -->
# Measurement review: board and block rev A.01

Owner: system-design-reviewer. 2026-12-25. DS = BMP581 data sheet, HS = Bosch's handling instructions, IAS = indicated airspeed.

**Verdict: YES, block and board may be ordered. No geometry changes for the measurement.** Condition: chamber vias ordered "Epoxy Filled & Capped". Two software changes and the bench tests come before anyone trusts the airspeed. Nothing has been measured.

## Error budget (sea level; 80 km/h = 302 Pa; 1 km/h = 7.6 Pa; 1 m = 12 Pa)
D = data sheet, C = calculated, A = assumed. Data sheet values are **typical, not limits**.

| Source, after zeroing | Pa | km/h at 80 | Vario or height | Origin |
|---|---|---|---|---|
| Offset against temperature, 0.5 Pa/K, 20 K, two sensors | 14 | 1.9 | 10 Pa = 0.8 m | D p. 10, C |
| Relative accuracy ±6 Pa, two sensors (700 to 1100 hPa, 15 to 55 °C) | 8.5 | 1.1 | 0.5 m | D p. 9, C |
| **These two together** | **16.5** | **2.2** | | C, confirms the 17 Pa |
| Strain changing with temperature, 20 K | 0 to 5; bad case 17 | 0 to 0.7; 2.2 | up to 1.4 m | A, see 1 |
| Gradient or self-heating, 2 K between sensors | 1 | 0.13 | 0.1 m | A, C |
| U1 heat, about 9 mW | below 0.1 | 0.01 | none | C |
| Short-term drift 1.5 Pa in 24 h, two sensors | 2 | 0.3 | 0.1 m | D p. 10 |
| Solder ±30, long term ±10 a year | 0 if zeroed each flight | 0 | height 2.6 m; about 3.6 m with ±30 absolute; QNH setting removes most | D p. 9, 10 |
| Sensor noise, 8x, two sensors | 0.42 | 0.06 | 0.005 m/s (project's value) | D p. 19 |
| Supply | not known | | | Bosch gives no rejection figure |
| Skew 3.6 ms, climb 5 / 20 m/s | 0.2 / 0.9 | 0.03 / 0.12 | none | C |
| Hoses 1 m and 2 m instead of equal, 5 m/s | 0.02 | 0.003 | | C, friction delay only |
| Hose tone, **per 1 Pa at the probe**, 1 / 2 / 4 m, at resonance | 6.5 / 5.7 / 4.1 | 0.86 / 0.75 / 0.54 unfiltered | 0.02 to 0.03 m/s | C |
| Same, tone within about 0.5 Hz of 50 or 100 Hz | 1 to 2 | 0.1 to 0.3 | **up to 0.15 m/s** | C |
| Wind 5 m/s on the pitot while zeroing | 15 | 2.0 | none | C |
| One open 0.3 mm via, 2 m hose | 2 % of port minus cabin: 6 | 0.8 | | C |
| Static port position | unknown, may be the largest | | | out of scope, flight test |

Cabin pressure is not a reference (absolute sensors). It enters only through leaks.

## Answers
1. **Strain.** Bosch gives no number, only "keep away from screws" (HS p. 14, 16); a web search found none either. The only anchor is solder shift, ±30 Pa from frozen-in stress (DS p. 10). If that corresponds to about 1000 microstrain (assumed), it is 0.03 Pa per microstrain: 264 gives 8 Pa, and U3 minus U2 3 Pa. Passing 17 Pa needs 0.16 on the difference, five times more, so it is unlikely but not excluded. The steady part is zeroed. What remains is change: aluminium grows about 9 ppm/K more than FR4, up to 170 microstrain for 20 K if the block grips fully. This is mostly equal in U2 and U3. Slip at the screws can make the zero jump. **Measuring the first boards is enough.**
2. **Hoses.** Full tube model: resonance 76 / 37 / 18 Hz with the block, gain 8.8 / 6.1 / 4.2, friction delay 0.12 / 0.48 / 1.9 ms. The estimates given were close (gain slightly low). The pressure conversion is 5.4 ms (DS p. 12), not 6: it attenuates only **0.2 / 0.7 / 3.1 dB at 21 / 42 / 83 Hz**. So averaging does not remove resonances. At 50 Hz sampling 42 Hz appears as 8, 83 as 17; 21 stays. At the sensor, 1 Pa there gives 0.13 / 0.12 / 0.09 km/h unfiltered and 0.003 / 0.006 / 0.003 m/s after the vario filters. Everything scales linearly. The real tone level in the aircraft is unknown.
3. **Cure: software, not the block.** A restrictor at the sensor end does nothing (gain 6.1 stays 6.1 with 0.8 mm). At the probe end 0.8 x 10 mm damps it to 1.1, but adds 4 to 16 ms, can block with water, and makes leaks 7 times worse: not now. The sensor's IIR runs after sampling and cannot remove aliases. **The block is good:** alone it resonates near 1000 Hz with 0.002 ms delay, and all three paths are alike. Smaller or wider gains nothing.
4. **Unequal hoses, volumes, skew:** below 0.2 km/h in normal flight. Unequal resonances matter more. Equal lengths within 0.5 m is right.
5. **After zeroing** temperature dominates, then relative accuracy, then possibly strain. The offset figure holds only from -5 to 65 °C.

## Findings
| No. | Level | Finding | Owner |
|---|---|---|---|
| 1 | Must, order | Fill and cap the 21 chamber vias, leak test every board | Layout, buyer |
| 2 | Must, before use | `air_calc.c` computes the shown IAS from single 50 Hz pairs. The planned mean of 3 is not there. Filter the pressure difference (about 0.3 s) before the square root for the display. | Software |
| 3 | Should | A tone near 50 or 100 Hz becomes a false slow vario that no later filter removes. Record one sensor in CONTINUOUS mode at 8x (about 155 Hz) with real hoses. If a tone is there: vary the trigger time by some ms, or use 16x (-4 dB at 50, -28 at 100 Hz; needs up to 15 ms, so the 12 ms rule must change). | Software |
| 4 | Should | Correct each sensor's offset with its own temperature after test B. Could bring 16.5 Pa near 10 (estimate). | Software |
| 5 | Should | 17 Pa is typical, not worst case. Increase the uncertainty below -5 °C and below 700 hPa. Zero after 10 min of warm-up. | Software |
| 6 | Note | Flatness 0.05 instead of 0.03 is acceptable for measuring if test A passes | Mechanics |
| 7 | Note | 10 mm of water in a hose is 98 Pa: traps matter more than anything on the board | Installation |

## Bench tests (limits are my judgement)
| Test | Pass |
|---|---|
| A. Ports joined, log before and after the screws, then loosen and tighten 3 times | Ptotal - Pstatic shifts at most 17 Pa, repeats within 5 |
| B. Ports joined, -10 to 40 °C, slowly, both ways, with and without block | At most 17 Pa per 20 K; back at the start within 5 Pa; block adds at most 5 |
| C. Closed ports, 10 min | Each sensor at most 0.4 Pa RMS, vario at most 0.01 m/s RMS |
| D. 5 V from 4.5 to 5.5 V, radio on and off | At most 1 Pa |
| E. T-piece, equal hoses, syringe 60 to 240 Pa/s | Difference at most 1 / 2 Pa plus noise |
| F. Small loudspeaker or fan at the hose end, 5 to 200 Hz, with 1, 2, 4 m | Resonances within 20 % of the model; no vario above 0.1 m/s |
| G. Leak, 1 kPa pressure and suction, one port at a time | At most 20 Pa a minute, other ports do not move |
| H. Water column at 100, 300, 1000 Pa after zero | Within 10 Pa at constant temperature |

If A or B fails with the block but passes without: fewer or softer screws, then a new pattern. Scripts, not in git: `team/files/keep/rev-a01/meas/`.

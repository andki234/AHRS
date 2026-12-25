# Electronics review: air data board and its meeting with the S3 DevKit

2026-12-25, by electronics-engineer. Subject: the schematic of rev C. Rev A.01 has the same circuit.
**Nothing is measured.** Each result is from a data sheet (page given), a calculation or LTspice.
Buses and pins: [INTERFACES.md](INTERFACES.md). Sampling: [AIRDATA_SENSOR_SETTINGS.md](AIRDATA_SENSOR_SETTINGS.md).

## Result

**The schematic is complete and approved for layout**, by calculation and simulation. Two faults outside the board must
be cured by the carrier board at the DevKit before flight.

Decided by the customer on 2026-12-25, and in the new schematic (still rev C):

- Channels 0 and 2 are swapped: **TE on 0, Ptotal on 1, Pstatic on 2**. The wires on the board get shorter.
- Finding 3: **B**, switched and current-limited 5 V on a carrier board. J1 keeps 4 pins.
- R13 is now Vishay CRCW120610R0FKEAHP: 10 Ω, 1 %, 0.75 W, pulse proof.

## Open findings

| No. | Severity | Finding | Proposal |
|---|---|---|---|
| 1 | Should fix, before flight | 5 V short to GND in the cable stops the S3 | The switch of finding 3 |
| 2 | Should fix, before flight | 5 V is beside SCL in J1. S3 limit: VDD + 0.3 V [1, p65] | 100 Ω in each, there |
| 3 | Should fix | RESET of U5 is only pulled up, so a locked switch cannot be freed | **Decided: B**, below |
| 4 | Should fix, in the README | The DevKit end of the cable has no key | Mark the wires, measure the plug first |
| 5 | Taste | U1's output rises above its input at power-off | None, see below |
| 6 | Taste | There are no test points | Use the pads of C2, C10 and R12 |

- **1:** the cable hangs on VCC_5V, which also feeds the S3's 3.3 V regulator [4, sheet 2]. FB1 and R13 come after the
  cable and do not help. Until the switch exists: 47 Ω, 1 W in the 5 V wire. The board itself is not changed.
- **3:** if SDA or SCL of a channel is shorted, opening that channel locks the bus, and U5 cannot be told to close it.
  All three pressures are lost, but not the attitude.
- **4:** reversed 5 V drives D1 forwards, and U1 below its limit of -0.3 V [5, p4].
- **5:** U1 allows at most 0.3 V [5, p4]. The model gives a pulse of 0.1 A, or 0.02 A with 47 Ω. A Schottky diode from
  output to input would cure it.

### Finding 3: B is chosen

| | A: RESET on J1 | B: switched 5 V at the DevKit |
|---|---|---|
| Air data board | J1 becomes SM05B-GHS-TB, 1.25 mm longer | No change |
| At the DevKit | One more GPIO and wire | A load switch, which needs a small board |
| Frees U5 | Yes | Yes, if 3.3 V falls below 0.75 V |
| Frees a hung sensor | No, only cuts it off | Yes |
| Also cures finding 1 | No, 47 Ω is still needed | Yes, if it limits the current |

**The carrier board does not exist yet.** Until it does, U5 stays locked until the power is removed by hand. The switch
must limit the current to at most 150 mA, be off while the S3 starts, and discharge its output.

## Checked, no change needed

| Subject | Result |
|---|---|
| I2C switch | Works. Passes 1.6 to 2.8 V [6, p6], pull-ups on both sides do the rest. 0 to 400 kHz [6, p1] |
| Low level | S3 behind 100 Ω: 0.23 V at U5 with one channel open, 0.35 V with three (sim). Limit 0.99 V [6, p4] |
| Sink current at 0.4 V | One channel open 1.9 mA, three 3.2 mA. U5 gives at least 3 mA [6, p6]: open one at a time |
| Rise time, 1 m cable | 282 ns (sim, 100 pF/m assumed), limit 300 ns at 400 kHz. **Thin**: 18 ns |
| U1, capacitors | 8.4 µF nominal on the output, limits 0.7 to 10 µF [5, p6]. Up to 9.3 µF with +10 % |
| U1, input voltage | 3.65 V at worst with 47 Ω. Needs 3.37 V plus a dropout of a few mV at 5 mA |
| R13, pulse | 5.2 W peak, 0.17 mJ when 5 V is plugged in (sim). Limit about 100 W for 0.1 ms, 30 W for 1 ms [9, p5] |
| R13, steady | 0.23 W at 150 mA. Rated 0.75 W at 70 °C [9, p1]. Same size, 1206 [9, p9] |
| Rise of 3.3 V at U5 | Needs 0.1 to 100 ms [6, p23]. Model 0.15 ms, with 47 Ω 0.85 ms |
| Rise of the sensor supply | At least 10 µs, or 10 Ω in series [7, p10, p49]. Both are met |
| Pins of the BMP581 | INT to GND as Bosch advises, if `int_en` stays 0 [7, p46]. CSB to VDDIO [7, p31] |
| SDA, SCL above VDDIO | About 0.4 V at start (calc), limit 0.3 V [7, p13]. Accepted: 0.1 mA. With 47 Ω 0.07 V |
| Other pins of U5 | A0 to A2 to GND: 0x70. RESET has its pull-up [6, p14]. SC3 to SC7 are open and never opened |
| D1 | Right pins, 3.5 pF. Breakdown at least 6 V [8, p2], the same as U1's limit: R13 and C1 protect U1 |
| Board off, S3 on | Internal pull-ups (45 kΩ [1, p65]) feed at most 0.15 mA through D1 and R1, R2. Keep them off |
| Board on, S3 off | Not possible in normal use: both hang on VCC_5V |
| Two USB ports, external 5 V | A diode for each port [4, sheet 2]. Espressif: use USB **or** the 5V pin, not both [3] |
| GPIO4, GPIO5 (and GPIO6) | Not strapping pins. Low glitch of 60 µs at power-up [1, p18], harmless here |
| GPIO47, GPIO48 | 1.8 V on this type of module [2, p12]. Do not use |
| Bluetooth | Peaks of 335 mA [1, p67] make noise on 5 V. Filter: -82 dB at 10 kHz (sim), unknown above 100 kHz |

## Calculations

| What | How | Result |
|---|---|---|
| Greatest current | U5 0.035, sensors 3 x 0.26, U1 0.025, SCL and SDA low 4.4 mA | 5.3 mA |
| Lowest input of U1 | 4.4 V USB - 0.45 V diode (both assumed) - 5.3 mA x (47 + 10) Ω | 3.65 V |
| Short in the cable | 5 V / 47 Ω. The same with 33 Ω: 0.15 A, 0.76 W | 0.11 A, 0.53 W |
| SCL to 5 V, with 100 Ω | (5 - 3.3 - 0.7) V / 100 Ω, 0.7 V assumed | 10 mA into the S3 |
| 3.3 V down to 0.75 V, 5 V switched off and left open | The S3 holds SCL and SDA low | About 30 ms |
| The same | SCL and SDA released, 3 to 25 µA of load (assumed) | 2 to 16 s |

**So option B must pull SCL and SDA down while 5 V is off.** Driving them as GPIO disconnects the I2C controller, so the
firmware uses the S3's pull-downs for 3 s instead, see [INTERFACES.md](INTERFACES.md), section 8. A switch that
discharges its output is better.

## Which DevKit it is

**Unknown.** The project only says 32 MB octal flash, 8 MB PSRAM, chip v0.1. That fits the module
ESP32-S3-WROOM-2-N32R8V, now end of life [2, p3]. The schematic used here is Espressif's DevKitC-1 V1.1. V1.0 has the
RGB LED on GPIO48 instead of GPIO38. On a copy, the 5V pin may be wired differently.

## Measure on the first board

| No. | What | How | Pass |
|---|---|---|---|
| 1 | The DevKit's 5V pin, nothing connected | Multimeter, each USB port alone, Bluetooth on | At least 4.0 V |
| 2 | 5 V and GND at the GH plug | Multimeter, plug not in the board | Right pins, right sign |
| 3 | Current of the board | Multimeter in the 5 V wire | Below 10 mA |
| 4 | 3.3 V at C2 | Multimeter | 3.23 to 3.37 V |
| 5 | Rise of 3.3 V at C2, 10 to 90 % | Oscilloscope, 5 V plugged in | At least 0.1 ms, no overshoot above 3.6 V |
| 6 | SCL and SDA at J1 and at one sensor, real cable | Oscilloscope, 10 pF probe, 30 to 70 % | Rise below 300 ns |
| 7 | Low level while a sensor answers | Oscilloscope at the S3 pin | Below 0.8 V |
| 8 | Recovery | Short SDA of one open channel at its pull-up | Two sensors come back, three without the short |
| 9 | Short 5 V to GND at the cable end, **only with 47 Ω or the switch fitted** | Power bank | The S3 keeps running |

No. 7 matters because Bosch gives the low level (20 % of VDDIO [7, p13]) without a current.

## Not checked

The layout, static discharge in practice, noise above 100 kHz, how U1 regulates in detail, temperature, radio
interference with aircraft equipment, and the parts' stock and rotation. The 1N5819HW and SGM2212 of the DevKit were
not checked against their own data sheets.

## Sources

All in [documents/](documents/README.md): [1] ESP32-S3 data sheet 2.2. [2] ESP32-S3-WROOM-2 data sheet 1.7.
[4] DevKitC-1 V1.1 schematic, 2022-11-30. [5] LP5907 SNVS798Q. [6] TCA9548A SCPS207H. [7] BMP581 DS004-13.
[8] USBLC6-2 DS4260 rev 7. [9] CRCW-HP 20043, read from its curves. On the web:
[3] [DevKitC-1 user guide](https://docs.espressif.com/projects/esp-dev-kits/en/latest/esp32s3/esp32-s3-devkitc-1/).

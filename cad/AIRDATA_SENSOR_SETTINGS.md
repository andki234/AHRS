# Sampling of the air data sensors

What the filter and the variometer need from the three BMP581 on the [air data board](airdata/README.md): Pstatic,
Ptotal and TE behind an I2C switch, on about 1 m of cable. Wiring, clock, pins and recovery are in
[INTERFACES.md](INTERFACES.md).

**Never a primary flight reference. Nothing here has been built or measured, and the firmware does not read the board
yet.**

Origin of each number: **[D]** data sheet, **[C]** calculated, **[A]** assumed or our own choice.
DS = Bosch BST-BMP581-DS004-13, TI = Texas Instruments SCPS207H, both in [documents/](documents/README.md).
Airspeeds in the tables are examples, not limits of any aircraft.

## Verdict: keep the I2C switch

Agreed with the interface-engineer on 2026-12-25, no change to the board. One cycle with all three sensors takes 3.1 ms at
200 kHz [C]. We need one every 20 ms. The order of reading does not matter, because the measurements are started by
the board's processor, almost at the same time. No interrupt wires, no SPI and no second connector are needed.

## Requirements

| Need | Value | Reason |
|---|---|---|
| Rate, all three sensors | At least 20 Hz [A], 50 Hz chosen | Vario filter 0.5 s, airspeed used at 10 Hz |
| Noise per sample | At most 1 Pa [A], 0.30 Pa chosen [D] | 1 Pa is 0.13 km/h at 80 km/h [C], far below the zero error |
| Skew between Pstatic and Ptotal | At most 5 ms [A], worst case 3.6 ms [C] | From middle to middle. See "Skew" |
| TE against Pstatic | At most 20 ms [A] | The vario uses TE alone. The other sensors only check it |
| Time stamp | Within 2 ms, `esp_timer` [A] | At 5 m/s climb, 2 ms is 10 mm of height. The noise is 25 mm [C] |
| Age when used | Filter at most 50 ms, vario 100 ms [A] | At 3 m/s², 50 ms is 0.5 km/h [C] |
| Lost samples | Airspeed not used after 100 ms [A] | At 3 m/s² the speed changes 1.1 km/h in that time [C] |

### Noise

Air density at sea level. Two sensors for airspeed, one for height and vario. The vario has two low-pass filters of
0.5 s in a row [C].

| Pressure oversampling | Noise [D, DS table 9, p. 19] | IAS at 60 / 80 / 150 km/h | Height | Vario, 50 Hz |
|---|---|---|---|---|
| 1x | 0.78 Pa | 0.20 / 0.15 / 0.08 km/h | 65 mm | 0.013 m/s |
| **8x** | **0.30 Pa** | **0.08 / 0.06 / 0.03 km/h** | **25 mm** | **0.005 m/s** |
| 16x | 0.21 Pa | 0.05 / 0.04 / 0.02 km/h | 17 mm | 0.0035 m/s |

The error left after zeroing is about 17 Pa for 20 degrees of temperature change (see the board's README):
3.0 km/h at 60, 2.2 at 80 and 1.2 at 150 km/h [C]. **The zero, not the noise, decides the accuracy of the airspeed.**
Noise from gusts, hoses and the TE tube is not in the table and will probably be larger.

### Skew

If Ptotal and Pstatic are not measured at the same moment, a change of pressure looks like airspeed. At 80 km/h [C]:

| Time between them | Climb or sink 5 m/s | 20 m/s | Disturbance of 20 Pa at 5 Hz [A] |
|---|---|---|---|
| 1 ms | 0.01 km/h | 0.03 km/h | 0.08 km/h |
| 5 ms | 0.04 km/h | 0.16 km/h | 0.4 km/h |
| 20 ms | 0.16 km/h | 0.64 km/h | 1.7 km/h |

Sound needs 2.9 ms for each metre of hose [C]. Hoses of different length therefore matter as much as the electronics,
and less than 1 ms between the sensors would gain nothing. **Make the Pstatic and Ptotal hoses about equally long.**

**Why not let the sensors run freely (NORMAL mode)?** Their clocks may be wrong by ±10 % each [D, DS table 4, p. 10].
Two sensors at 50 Hz then slide past each other, and the skew wanders between 0 and 20 ms. With 1 % difference one
turn takes 2 s, which looks like a slow wave in the airspeed [C]. It would be usable, but it is worse and not simpler.

## Sensor settings

Written to each sensor after its start, in standby, then read back and compared. Write `ODR_CONFIG` first, then wait
2.5 ms.

| Register | Value | Meaning | DS page |
|---|---|---|---|
| `ODR_CONFIG` 0x37 | 0xBC | Standby, deep standby off. Rate field 50 Hz, not used in forced mode | 64, 65 |
| `DSP_CONFIG` 0x30 | 0x03 | Compensated values, taken before the IIR filter (as after reset) | 61 |
| `DSP_IIR` 0x31 | 0x00 | IIR filter off, for pressure and temperature | 62 |
| `OSR_CONFIG` 0x36 | 0x58 | `press_en` = 1, `osr_p` = 8x, `osr_t` = 1x | 64 |
| `FIFO_SEL` 0x18 | 0x00 | No FIFO (as after reset) | 55 |
| `INT_SOURCE` 0x15 | 0x01 | Allows `drdy_data_reg` in `INT_STATUS`. The INT pin stays off | 25, 54 |
| `ODR_CONFIG` 0x37 | 0xBE | **The trigger:** forced mode, one measurement, then standby by itself | 16, 65 |

- **Forced mode** is what Bosch recommends for "host-based synchronization" (DS 4.3.3, p. 16).
- **IIR filter off**, because it adds delay that depends on the rate and hides a sudden fault. The program filters
  instead: lightly for the airspeed, more for the vario.
- Before the settings: `CHIP_ID` (0x01) must be 0x50; `STATUS` (0x28) must show `status_nvm_rdy` = 1 and
  `status_nvm_err` = 0; read `INT_STATUS` once to clear `por` (DS p. 18, 51, 58).

## One cycle, every 20 ms

1. Wake up. If the last trigger is under 12 ms ago, wait out the rest. For Pstatic, Ptotal and TE in turn: open its
   channel, read 11 bytes from 0x1D to 0x27 in one burst. They are temperature, pressure, four reserved bytes and
   `INT_STATUS`. These are the results of the **previous** trigger.
2. For Pstatic, Ptotal and TE in turn: open its channel, write the trigger, note `esp_timer_get_time()`.
3. Close all channels. Hand the three pressures to the filter as one struct.

The task never waits for a conversion. Pressure = 24 bit unsigned / 64 in Pa, temperature = 24 bit signed / 65536 in
°C, lowest byte first (DS p. 22, 56, 57). The burst read keeps the bytes of one measurement together
(DS 4.5.1, p. 22).

| Step | Time |
|---|---|
| Sensor starts after the trigger | At most 3 ms [D, p. 11] |
| Measures, temperature 1x and pressure 8x | 6.4 ms, at most 6.7 ms [D, p. 12] |
| Ready after the trigger | At most 9.7 ms [C] |
| Available before the first read, at 200 / 100 kHz | 17.5 / 15.0 ms, less the driver's time [C] |

| I2C clock | Cycle on the wire, 614 clocks [C] | Share of 20 ms |
|---|---|---|
| 100 kHz | 6.1 ms | 31 % |
| **200 kHz, start value** | **3.1 ms** | **15 %** |
| 400 kHz | 1.5 ms | 8 % |

The interface-engineer chose 200 kHz. 100 kHz is the lowest the BMP581 allows (DS table 4, p. 11), 400 kHz the highest of
the switch (TI p. 1). The sensor settings work at all three. The driver's own time is not included; it must be
measured.

**Triggers one at a time or together?** Both meet the 5 ms. The start-up time is given only as "at most 3 ms", so the
worst case counts one sensor as instant and the other as 3 ms late.

| | One at a time | Three channels open, one write |
|---|---|---|
| Worst skew Pstatic to Ptotal | 3.6 ms at 200 kHz, 3.9 ms at 100 kHz [C] | 3.4 ms [C] |
| Missing answer of one sensor | Seen at once | Hidden by the answers of the others, seen in the next cycle |
| Current that must be pulled low at 0.4 V | 1.9 mA [C] | 3.2 mA [C]; the switch is only sure to manage 3 mA (TI p. 6) |

TI allows several open channels (TI p. 1). We chose **one at a time**. If something delays the task so that the
Pstatic and Ptotal triggers are more than 1.5 ms apart, that pair is not used for airspeed.

## Time stamps and use

- **Time of a sample = its trigger + 5.2 ms**, from the last trigger that the sensor answered. The middle of the
  measurement lies 3.5 to 6.9 ms after the trigger [C], so the error is at most ±1.7 ms.
- A sample is about 11 to 17 ms old when the cycle that reads it ends, at 200 kHz [C]. After that comes the wait for
  the filter.
- **Own task, own I2C bus.** One cycle would block the attitude loop, which runs every 5 ms. Core and priority are in
  INTERFACES.md: the task may be late, as the trigger is stamped, not assumed. Pass the newest set through a queue of
  length 1.
- **Filter:** dynamic pressure = Ptotal - Pstatic - zero. Give the mean of the newest 3 sets, 10 times a second, with
  the time of the middle one: about 40 ms old [C]. More sets would exceed the 50 ms. The filter keeps 0.6 s of history
  for GPS already (`HIST_N` in `engine_eskf_priv.h`), so an age is nothing new. The uncertainty comes from the zero,
  not from the noise. The same error is in every sample: averaging does not remove it.
- **Low speed:** airspeed is the square root of the pressure, so near standstill it says almost nothing. Use the
  pressure with its uncertainty, and never conclude "speed is zero" from it.
- **IAS and TAS:** the filter works with true airspeed. At 3000 m it is 16 % above IAS [C]. Air density needs the
  outside temperature: 10 degrees wrong gives 2 % of TAS [C]. The sensor's own temperature is that of the board, not
  of the air.
- **Vario:** from TE alone, height change = -(change of pressure) / (density x g). Use the measured time between
  samples, not 20 ms.
- **Zero** before each flight with the aircraft still and no wind on the pitot, as the mean of at least 10 s.

## When a sensor is not to be trusted

A sample is **new** only if the transfer succeeded, it was read at least 12 ms after its trigger, `drdy_data_reg` = 1,
`por` = 0 and bits 5 to 7 of `INT_STATUS` are 0. Without the 12 ms, a measurement that ends during the burst can give
the old value with the new flag (DS 4.5.1, p. 22). The registers keep the last measurement in standby (DS 4.3.1, p. 16),
so a sensor that missed its trigger still answers, with an old value.

| Fault | Seen by | Action |
|---|---|---|
| No answer, or bus held low | I2C error or timeout | No sample. Reset the bus, try again once a second |
| Old value | `drdy_data_reg` = 0, or read under 12 ms after the trigger | No sample |
| Sensor restarted and lost its settings | `por` = 1 (DS p. 26, 27) | Throw away the sample, write the settings again |
| Never measured | 0x7F7F7F after reset = 130558 Pa, out of range | No sample |
| Stuck | 10 equal raw pressures in a row, 0.2 s. Noise makes 1.5 % of neighbours equal [C] | Restart the sensor |
| Out of range | Outside 30 to 125 kPa (DS p. 8) or not a finite number | No sample |
| Impossible jump | Pstatic faster than 1200 Pa/s, which is 100 m/s [A] | No sample. 5 in a row: sensor failed |
| Hose off or swapped | Ptotal - Pstatic below -50 Pa [A] | Airspeed failed |
| Hose blocked | Pstatic still while the GPS height changes | Airspeed failed |
| Airspeed or TE wrong | See below | Larger uncertainty; limits from flight data |

**TE as a check.** A TE tube gives about Pstatic minus the dynamic pressure [A], so Pstatic - TE should be close to
Ptotal - Pstatic. Without a tube, TE and Pstatic are joined and should be equal.

- Without a new sample the uncertainty grows from the first missed one. **After 100 ms the airspeed is invalid, after
  200 ms the vario too.** They are shown as missing, never as the last value.
- Pstatic lost: no airspeed. Ptotal lost: no airspeed. TE lost: no vario. The others go on.
- Switch, cable or supply lost: all three are lost. **This must never stop the attitude**, which works without air
  data, with more doubt. Air data that disagrees with the filter is refused, as is done with GPS.
- A sensor that holds SDA low can block the other two until the board loses power, as the switch's reset pin is not on
  the connector. We accept this, because air data is optional. INTERFACES.md proposes a switch for the 5 V as the
  cure.

## The sensors we have

| Sensor | Now | Fits? |
|---|---|---|
| Gyro and accelerometer | 417 Hz through a FIFO, read every 5 ms | Yes. Its covariance step, 104 Hz, is faster |
| Compass | 80 Hz, read every 10 ms, on the IMU's bus | Yes, not touched |
| GPS | 5 Hz, 80 to 150 ms old in the simulator, stamped with the time pulse | Yes. Air data is much fresher |
| Air data | 50 Hz, about 20 ms old, on the second I2C bus | New |

`ahrs_engine_t` has no input for air data yet, and the simulator has no pressure sensors. Both are needed before the
filter can use it.

## Open questions

1. Does the aircraft have a TE tube? It decides whether TE checks the airspeed or Pstatic.
2. Is an outside air temperature sensor wanted? Without one, TAS uses a standard atmosphere.
3. Is the zero also stored, or only set at the start? Setting it in wind on the ground would give a wrong airspeed.
4. The limits for jump, reversed hoses and TE check are assumed, and need recorded data.

## Measure

**Bench**

1. Time from trigger to `drdy_data_reg` for each sensor, warm and cold. It must stay below 10 ms.
2. Noise at 8x with closed ports, then with the hoses on. Expected about 0.3 Pa.
3. Skew: join Pstatic and Ptotal with a T-piece and equal hoses, then push a syringe quickly. The difference must stay
   near zero. Repeat with the real hoses.
4. Zero against temperature, from cold to warm. Expected up to about 17 Pa for 20 degrees.
5. Length of a whole cycle, also with GPS, USB and Bluetooth busy, and the largest time between the Pstatic and Ptotal
   triggers.
6. Faults: pull the cable, short SDA to ground, take away and return the supply. No old value may be shown, and the
   attitude must not change.

**Flight**

1. Pressure noise at several speeds and with open and closed windows.
2. Airspeed against GPS speed on opposite headings, to find the error of the static port.
3. Vario against GPS height, and TE against the other two when pulling up.

Calculated with a small Python program that is not part of the project.

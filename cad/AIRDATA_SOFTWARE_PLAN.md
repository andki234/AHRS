# Air data: firmware plan

2026-12-25. **A plan, nothing here is tested.** Never a primary flight reference. Where
[SOFTWARE_BREAKDOWN.md](team/SOFTWARE_BREAKDOWN.md) differs, that file applies. What is written: [HANDOVER.md](team/HANDOVER.md).

Sensors, settings, limits and time stamps: [AIRDATA_SENSOR_SETTINGS.md](AIRDATA_SENSOR_SETTINGS.md). Pins, clock and cable:
[INTERFACES.md](INTERFACES.md). This file says how the program does it, and where it differs from them.

Marks: **[S]** read in the source of ESP-IDF v6.1.1 or in our firmware. **[D]** data sheet. **[C]** calculated.
**[A]** assumed or our own choice.

## First requirement, from the customer

**If no air data board is detected, the software works exactly as before and does not use air data.** The rules and the
proof are in [SOFTWARE_BREAKDOWN.md](team/SOFTWARE_BREAKDOWN.md), sections 1 and 5. They stand above everything below.

## In short

- **No change to the board.** The firmware works with J1 as it is, and with either channel order.
- One new task reads the board on its own I2C controller. The sensor loop only collects a finished result and never
  waits for it.
- Pressures, airspeed (IAS) and vario first go only to the screen and the recording. The attitude filter gets them in
  a later step, after a separate yes from the customer.
- Board missing, cable broken or sensor faulty: the values are gone from the screen, the attitude goes on.

## Parts

| Component | Contents | ESP-IDF |
|---|---|---|
| `components/air_data/` | Decode, checks, cycle, state machine, zero, IAS, vario. Plain C, runs on the PC | No |
| `components/air_bmp581/` | I2C bus, pins, task, queue. Connects `air_data` to the hardware | Yes |
| `components/ahrs_task/` | Collects the result in the sensor loop, sends the packets, takes the zero command | Yes |

`air_data` reaches the hardware through a struct of functions: write, read, pin levels, pull-downs, 5 V on or off,
wait, clock. On the PC a false bus takes their place. Recovery is the part most likely to be wrong, and this way it is
tested without hardware.

```c
esp_err_t air_start(const air_pins_t *pins); // once, at start-up. Creates queue and task, does not wait
bool air_poll(air_out_t *out);               // newest result, true if new. Never waits. Sensor task only
void air_request_zero(void);                 // sets a flag. Sensor task only; the answer comes in air_out_t
```

`air_out_t` is published as one struct: a running number, three pressures and temperatures, which of them are new,
dynamic pressure with its uncertainty, IAS, vario, a validity flag for each, the state of the zero, time and counters.

| Task `air` | Value | Reason |
|---|---|---|
| Core, priority | 0, 4 [A] | Away from the attitude (core 1, 17), below Bluetooth sending (5) |
| Stack | 4096 bytes, static [A] | Measure under faults, keep 25 % free |
| To the sensor loop | Static queue of length 1, `xQueueOverwrite()` | Only the newest counts. Missed ones are counted |
| Task watchdog | Not registered | A fault here must not restart the board |
| Heap | Bus and devices, by the task itself, once at start-up | Its interrupt then runs on core 0 |

`main.c` calls `air_start()` last. An error is logged, and the start goes on.

**After a crash the air data stays off.** A bug in this task, for example a stack overflow, restarts the whole board,
and no plan can exclude that. So: if `esp_reset_reason()` says panic or watchdog, `air_start()` is not called until
the next power-up. The attitude then cannot be caught in a circle of restarts by this task.

## Read cycle, every 20 ms

1. Wake with `xTaskDelayUntil()`. If the last trigger is under **12 ms** ago, wait out the rest.
2. For Pstatic, Ptotal, TE: open the channel, read 11 bytes from 0x1D.
3. For Pstatic, Ptotal, TE: open the channel, trigger. Take the time before and after the transfer.
4. Close all channels. Check, calculate, publish one struct.

- **Why 12 ms:** a measurement takes at most 9.7 ms [C]. If it ends during the burst, the data registers keep the old
  value until the burst is over (DS004-13 4.5.1, p. 22) [D], but `INT_STATUS` is read last and may already say new.
  The data sheet does not exclude it, so `drdy` alone is not proof.
- **A value is new only if** the transfer succeeded, `drdy` = 1, `por` = 0, bits 5 to 7 of `INT_STATUS` are 0 and the
  12 ms were kept. A dead bus that reads as only zeros or only ones then never becomes a pressure.
- If a trigger transfer took over 2 ms, its time is not known: that sample is thrown away. If over 1.5 ms pass from
  before the Pstatic trigger to after the Ptotal trigger, the pair gives no airspeed.
- 3.1 ms on the wire at 200 kHz [C], and the driver's time, which is not measured.

## State machine

| State | What happens | Leaves when |
|---|---|---|
| **LOST**. At the start: 5 s, then the task ends | S3 pull-downs on. Once a second: read SCL and SDA. No transfer | Both high: START |
| **START** | Pull-downs off, close all channels, set up each sensor, trigger | A sensor answers: RUN. None: LOST |
| **RUN** | Read cycle. A failed sensor is set up again once a second, at most one in a cycle | The bus fails: LOST |
| **POWER** (only with a 5 V switch) | 5 V off, pull-downs on, 3 s, 5 V on, 20 ms | Always to LOST |

1. **Pull-downs as a test.** Without the board, SCL and SDA float, because the S3 pull-ups must stay off. With the
   S3's weak pull-downs (45 kΩ typical) the lines are low without a board and high (3.15 V [C]) with its 2.2 kΩ. No
   driver call, no log lines. They are off in RUN, because they would make the edges about 7 % slower [C].
2. **SDA low, SCL high:** `i2c_master_bus_reset()`, wait 2 ms, read the pins again. **SCL low:** a reset cannot help.
3. **Which one is at fault?** The driver returns the same code for "no answer" and "timeout" [S]. After any error the
   program closes all channels. If the switch answers, it was the sensor. If not, it is the bus: end the cycle, go to
   LOST.
4. **A bad channel:** if the bus fails twice with the same channel open, and no good read from it in between, that
   channel stays closed until the next power-up. The other two go on, if the bus came free again.
5. **POWER** comes after three failed tries, at most twice a minute. Without the switch, a bus that the nine clocks do
   not free stays lost until somebody cuts the power.
6. Limit of a transfer: 10 ms. After a NACK the driver can spin for 10 ms more [S]. The cycle ends at the first bus
   fault, so a dead bus costs a few tens of ms, then a second of rest. Core 0's idle task always gets to run.

### Differences from INTERFACES.md, section 8

| There | Here | Why |
|---|---|---|
| The bus reset can spin for 50 ms | It returns at once, even if the bus is held | No such wait on the S3 [S] |
| NACK and timeout are told apart | Ask the switch, see 3 above | Same error code [S] |
| SCL and SDA driven low without 5 V | Pull-downs | GPIO output disconnects the I2C controller; see below [S] |
| 100 ms power-off | 3 s | Through pull-downs 0.3 to 0.6 s to 0.75 V [C], and 45 kΩ is only typical |

On the S3 `i2c_ll_master_is_bus_clear_done()` always returns false, so the driver does not wait. After a pin has been
used as GPIO output, the bus reset does not connect the controller again, and a new bus needs heap.

## From pressures to values

- **Validity and age limits** as in AIRDATA_SENSOR_SETTINGS.md. After 100 ms without a new pair the airspeed is invalid, after 200 ms
  without TE the vario. Then the packet holds zeros and a cleared flag, never the last value.
- **IAS** = sqrt(2 x (Ptotal - Pstatic - zero) / 1.225). Below 3 times the uncertainty (about 50 Pa, 33 km/h [C]) it
  is not shown as a number.
- **Uncertainty** = sqrt(2) x sqrt(6² + (0.5 x degrees since the zero)²) Pa: 17 Pa for 20 degrees [C], from typical
  data sheet values. To be replaced by measured ones. The error of the static port comes on top and is unknown.
- **Vario** from TE alone, two filters of 0.5 s, with the measured time between samples. Invalid for 2 s after a gap.
- **No airspeed limits and no aircraft type** in the program.

### Zeroing Ptotal against Pstatic

1. The user covers or shelters the pitot and presses ZERO.
2. The board takes the mean of 10 s. It refuses if the IMU moved, if over 10 % of the samples were missing, if the
   noise was over 1 Pa or the zero over 150 Pa [A], and says why.
3. Without a zero there is **no airspeed**, only pressures. The vario needs no zero.
4. Steady wind cannot be seen: 5 m/s on the pitot is 15 Pa [C], and would later be missing from the airspeed.
5. The zero lives in RAM. A sensor that restarts keeps it. A board that restarts loses it: decision 2.

## Into the attitude filter: later, and only after a yes

- `ahrs_engine_t` gets one more function: `air(state, dynamic pressure, uncertainty, air density, age)`. The sensor
  loop calls it 10 times a second with the mean of three samples. Other engines get an empty one.
- It replaces the guess "usual airspeed" when GPS is gone. That is where the filter is weakest today: long turns
  without GPS. The zero error is the same in every sample, so it must be fused as a slowly changing error, like the
  existing `fuse_rule()`, not as independent noise.
- Below 3 times the uncertainty it is not used. It never says "speed is zero", and it does not decide air or ground
  alone.
- Airspeed that disagrees with GPS and wind is refused, like a bad GPS fix. **Without GPS a slowly leaking or blocked
  hose may not be seen.** The simulator must show what that does to the horizon before this goes on the board.

## USB, Bluetooth and screens

`LINK_VERSION` 8 becomes **9**, once for all packets below. `display/ahrs_link.py` and `android/` (`core/Link.kt`)
change in the same step: an old program refuses the new board and says so.

| Packet | Rate | Contents |
|---|---|---|
| `LINK_AIR` = 8 | 50 Hz. **Nothing until a board has been detected** | Flags, pressures, dynamic pressure, its doubt, IAS, vario, age |
| `LINK_AIR_HEALTH` = 9 | 1 Hz. **Nothing until a board has been detected** | State, sensor faults, temperatures, zero, counters, longest cycle, free stack |
| `LINK_AIR_ZERO` = 17 | From the PC | Zero now |

- 50 Hz with about 40 bytes is 2.8 kB/s [C] on top of about 16. Needed for recordings, which must come before the
  filter. If Bluetooth then drops packets, the phone gets every fifth.
- Only the sensor task calls `telemetry_send()`, as today: its packet number is not made for two tasks [S].
- **The phone cannot send to the board** [S], so ZERO works only from the PC. A push button on GPIO18 is possible
  later: decision 1.
- Screens: IAS and vario get their own fields. The present `TAS EST` stays and is never mixed with IAS. Lost: `---`
  with a red mark. Never seen since the start: nothing is shown.

## What can still reach the attitude

| Shared | Protection |
|---|---|
| 5 V | **None in the program.** A short in the cable stops the S3, see INTERFACES.md section 10 |
| A crash in the new task | **Restarts the board**, so the attitude is gone until it has started. Then no air data |
| CPU of core 1 | Only `air_poll()`, a packet, later a filter step. Seen in `busy_permille`, `filter_max_us` |
| I2C | Own controller, own interrupt on the other core |
| Heap | Only at start-up |
| Log on UART0 | One line for each change of state, not for each error |
| Flash | The air data never writes to it |

## Steps

Each step is built, tested and committed alone. Steps 1 to 3 need no board.

| # | Result | Done when |
|---|---|---|
| 1 | `air_data` | Unit tests on the PC pass, see below |
| 2 | Packets, version 9, with made-up values | The tests in `test/host/`, `display/` and `android/test/` pass |
| 3 | Task on the DevKit, **no board connected** | 1 hour: no gaps, no log noise, sensor loop as busy as before |
| 4 | Real board on the bench: pressures in the recording | Bench table passes |
| 5 | Zero, IAS and vario on the screens | Syringe and water column give the right values |
| 6 | Recordings: car, then flight | Limits marked [A] checked against real data |
| 7 | Simulator with pressures, then the filter | See below. **Ask before the board gets it** |

### On the PC

- Decode with byte patterns: normal, 0x7F7F7F, all 0x00, all 0xFF, negative temperature.
- The false bus gives: no answer from one sensor, bus dead, SDA held until nine clocks, SDA held until power-off, one
  channel that kills the bus, `por` in the middle, old value with `drdy` = 0, late wake-up, equal values, cable gone
  and back. Checked each time: **no value marked new that is not**, the time until invalid, the way back, the other
  sensors.
- Zero: movement, wind noise, too large, missing samples. Vario: constant climb, noise, gaps, uneven times.
- Filter: a flight **without** air data gives exactly the same output as before the change, bit for bit. With air
  data: zero error, delay, loss, blocked hose, swapped hoses. `sim/run.py`, `sim/attack/regress.py`, no new hazard
  time.

### On the DevKit

`test/target`: `air_data` runs on the S3, stack and time are measured, and the 12 ms rule holds while Bluetooth sends.

### On the bench

Fault by hand, attitude running and being recorded. **Every time the attitude goes on without gaps and no old pressure
is shown.** The first two need the 47 Ω or the switch in the 5 V wire if a wire could touch 5 V.

| Fault | Expected |
|---|---|
| Plug out, in, 20 times | Invalid within 100 ms (vario 200 ms), back within 5 s |
| SDA to GND, SCL to GND, 1 s and 1 minute | The same |
| SDA of one open channel to GND | All lost, or two come back. Shows whether RESET or the 5 V switch is needed |
| 5 V off and on | `por` seen, set up again, zero kept |
| Bluetooth, USB and GPS busy, calibration saved | Longest cycle below 12 ms, late samples counted, none wrong |
| Each port alone with the syringe | The right pressure moves: catches swapped channels and hoses |

And the measurements in AIRDATA_SENSOR_SETTINGS.md, "Measure".

## Questions, as they stood when the plan was written

**The state of each one is in [STATUS.md](team/STATUS.md), the only list of decisions** (rows 2, 9, 11, 25, 30 to 33).

| # | Question | Advice |
|---|---|---|
| 1 | Zero with a button on the PC only? The phone cannot send | Yes, first. By itself it could learn a steady wind |
| 2 | Keep the zero after a restart in flight? | Not now. Storing writes flash, only allowed on the ground |
| 3 | RESET wire (A) or switched 5 V (B)? | **Decided: B**. Not needed to begin |
| 4 | Is there a TE tube, and how fast should the vario be? | Start with 0.5 s twice |
| 5 | Air data off after a crash until the next power-up? | Yes |
| 6 | Units: km/h and m/s, or knots and feet a minute? | **Decided 2026-12-25: metric.** km/h, m for height, m/s for the vario. The screens show knots and feet today and must change |
| 7 | May the filter use airspeed? | Decide after step 6, with real recordings |

## Not checked

Everything marked [A]. The driver's own time for a transfer. Whether the nine clocks free a BMP581 behind the open
switch. The spread of the S3's pull-downs. Whether Bluetooth carries the extra packets. The time of a restart after a
crash.

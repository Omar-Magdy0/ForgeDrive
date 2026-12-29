# Position feedback

[PosDriver](@${fdBase}$@/ForgeDriveMC/PosDriver/PosDriver.h) owns motor position reconstruction, reference state and commutation timing. [PmsmControl](@${fdBase}$@/ForgeDriveMC/PmsmControl/PmsmControl.cpp) receives a reference to one position instance. The [Hall](../fdlib/driver/Hall.md) and [encoder](../fdlib/driver/Encoder.md) drivers provide physical samples and events. The control algorithms consume the same feedback regardless of source.

## Configuration and binding

```sh
python3 tools/fd.py ForgeDriveMC build --device host --position Hall
python3 tools/fd.py ForgeDriveMC build --device stm32f401xc --release --position Encoder
```

The default is Hall. The CLI sets the CMake `FDMC_POSITION` selection for motor 1. Both sources are generated from the target's `positionInputs` in [FdDrvCfg.py](@${fdBase}$@/ForgeDriveMC/FdDrvCfg.py). The example STM32F4 board uses PB0–2 for Hall A/B/C, TIM4 CH1/CH2 on PB6/7 and PB5 for Z. Verify pin assignments, polarity and electrical alignment against the actual board and motor before enabling a drive.

[Sys.cpp](@${fdBase}$@/ForgeDriveMC/PmsmControl/Sys.cpp) binds the generated `Hall1` and `Encoder1` events to the selected position object. Each additional motor needs its own object, generated instances and event definitions forwarding to that object. The application supplies the binding at construction. No global sensor lookup or allocation occurs in the update path.

The default configuration uses six pole pairs, positive direction, Hall order 1, 5, 4, 6, 2, 3 and 4096 decoded counts per mechanical turn. The configured motor model sets the pole-pair count once. Change it only while idle. A change restarts estimation and clears references. The encoder then requires fresh electrical alignment. Change source, order, direction or resolution by constructing a new configuration with the previous instance stopped.

## Feedback and references

```cpp
// During commissioning, with the drive idle and the rotor at a known angle.
auto& position = motor.position;
if (position.Read().valid) {
  position.Reference(0);
  position.Align(8192);
}
const auto sample = position.Read();
if (sample.Ready()) {
  const int32_t mechanical_Q31 = sample.MechanicalAngle();
  const int16_t electrical_Q15 = sample.eTheta_Q15;
  (void)mechanical_Q31;
  (void)electrical_Q15;
}
```

| Quantity | Representation |
|---|---|
| `theta_Q31` | Signed 64-bit mechanical turns scaled by 2³¹. Zero is the startup baseline plus the configured mechanical offset until referenced. |
| `MechanicalAngle()` | Low 31 bits of position, wrapping at one mechanical turn. |
| `eTheta_Q15` | Electrical phase in 0–32767, one turn per 32768 units. Mechanical motion is multiplied by pole pairs before wrapping. |
| `omega_Q15` | Signed 32-bit mechanical turns per second scaled by 32768. Positive rotation follows the configured forward direction. |

`Read()` copies position, velocity, phase and status under one driver guard. `ElectricalAngle(out)` returns false without writing the output when electrical feedback is unavailable. Neither getter advances estimation. See [control numerics](../ControlNumerics.md) for the FOC convention.

- `Init()` initializes the selected driver and samples its baseline. `Reset()` resamples the live input, cancels pending events and clears estimator history and explicit references. `Deinit()` stops input and invalidates feedback.
- `Reference(position_Q31)` assigns the current mechanical position without changing electrical phase or velocity. With index referencing enabled, the first index before a mechanical reference establishes mechanical zero only. Later pulses preserve multi-turn position. `Align(angle_Q15)` establishes electrical phase at the current estimate. The electrical offset is added afterward. Changing either reference or the offset cancels pending commutation.
- `valid` indicates usable relative position. `referenced` indicates an explicit mechanical reference. `aligned` indicates known electrical phase. `Ready()` requires validity and alignment. `speedReady` indicates a velocity estimate is available.
- Invalid input, ambiguous half-range count differences and arithmetic overflow invalidate the estimate and cancel delivery. Reset after correcting the cause. Angle wrapping is intentional. The multi-turn position never silently wraps.

The driver does not excite the rotor. The commissioning procedure must establish the known rotor angle before calling `Align`. An incremental encoder without that step can report relative motion while the drive remains idle.

## Estimation

Hall initialization uses the mapped sector midpoint. This gives a coarse electrical estimate with up to half a sector of uncertainty and no absolute mechanical reference. A valid adjacent transition establishes direction and the entry boundary. Two successive edges in the same direction give a period and speed. PWM interpolation advances at most one sector using that period. Reversal starts a new period measurement. A duplicate is ignored. Invalid states, discontinuous history and nonadjacent transitions invalidate the estimate.

After the configured timeout, normally 100 ms, Hall holds the last estimate and reports zero speed. This represents standstill or missing edges. A stationary signal alone cannot distinguish the two. Multiple edges between samples can conceal motion. The initial midpoint also limits the accuracy of relative mechanical displacement.

The encoder uses four decoded counts per quadrature cycle. PWM samples the 16-bit counter and extends the shortest signed difference across rollover. XMC estimates velocity from the count change during its period. Index delivery uses the counter sample provided by the driver. The default 100 turns/s speed bound and 4096 counts/turn require an acquisition interval strictly below 80 ms. In general the limit is 32768 divided by decoded counts per revolution and maximum mechanical turns/s. A missed interval that aliases into a smaller count difference is undetectable. The caller must maintain the stated cadence.

## Execution and commutation

PWM calls `PwmTick(period_ns)` in all modes, including idle. XMC calls `XTick(period_ns)` and publishes one coherent mechanical sample. Hall interrupts process physical transitions, while encoder sector crossings are detected during sampling. The driver uses the existing recursive Host guard or saved STM32 interrupt mask for coupled state, including 64-bit values. Serialize lifecycle and calibration operations with control mode changes. Keep callbacks bounded and nonblocking.

`SetCommutation(callback, context)` enables events. Passing null disables delivery and clears pending work. Each event provides the entered electrical sector 0–5, direction ±1 and reference and delivery times on the PWM time axis. Hall reports the mapped sector at the transition. Encoder reports the final sector if one sample crosses several boundaries. No skipped intermediate events are replayed. FOC leaves delivery disabled.

Zero delay dispatches synchronously from the detecting context. For nonzero delay the first PWM update reaching the requested interval delivers the event. A newer crossing replaces the pending event, including on reversal. A delay longer than every crossing interval can therefore suppress delivery indefinitely. Reset, disable, invalidation and delay changes cancel pending delivery. Estimation continues independently.

The clock sums supplied PWM periods. At 20–40 kHz one tick is 50–25 µs. A Hall edge between ticks uses the most recent tick timestamp, so physical delay can differ from the request by up to one tick in either direction under regular service. Encoder detection adds up to one tick of sampling latency, followed by less than one tick of delay rounding. Interrupt latency, missed updates and clock drift add to these bounds.

## Control and verification

FOC and commissioning require electrical readiness. Speed and position control additionally require a velocity estimate. Position control requires a mechanical reference. Requests lacking these guarantees return `PmsmErr_ConfigNotAllowed`. Loss of required feedback returns the drive to idle and floats the bridge on the next PWM scan. No automatic restart follows recovery.

The [SIL provider](@${fdBase}$@/ForgeDriveMC/PosDriver/PosDriverSIL.cpp) converts simulated rotor position into Hall states or decoded count increments before each scan. The simulation supplies known startup references for its encoder. The estimator receives the same driver events and reads as on STM32.

```sh
python3 tools/fd.py ForgeDriveMC build --device host
cmake --build ForgeDriveMC/build/host/debug --target PosDriverTests
ForgeDriveMC/build/host/debug/PosDriverTests
```

The [headless tests](@${fdBase}$@/ForgeDriveMC/PosDriver/test_PosDriver.cpp) exercise both sources through generated Host drivers, the real motor model and a test bridge. They compare position, wrapped phase and speed against model quantities at 10 and −30 turns/s. These tests do not establish interrupt latency, target execution time or physical alignment.

# Position feedback

[PosDriver](@${fdBase}$@/ForgeDriveMC/PosDriver/PosDriver.h) defines common feedback, referencing and execution context notifications. [PmsmControl](@${fdBase}$@/ForgeDriveMC/PmsmControl/PmsmControl.cpp) receives a reference to one position instance. The [Hall](../fdlib/driver/Hall.md) and [encoder](../fdlib/driver/Encoder.md) drivers provide physical samples and events. The control algorithms consume the same feedback regardless of source. See the [position binding decision](adr/PositionFeedback.md).

## Configuration and binding

```sh
python3 tools/fd.py ForgeDriveMC build --device host
python3 tools/fd.py ForgeDriveMC build --device stm32f401xc --release
```

The `firmwareConfig` table in [FdDrvCfg.py](@${fdBase}$@/ForgeDriveMC/FdDrvCfg.py) uses `host` for Host SIL and `nonHost` for all other targets. The defaults are Model and Hall respectively. Edit the corresponding `position` entry to choose Hall, Encoder, OpenLoop or Host-only Model. The board configuration selects the driver bindings. The firmware generator writes the same position choice to `Fdmc/Fdmc.cmake` for CMake. For Hall and Encoder, `drvCfg(ctx)` adds the selected entry from `positionInputs` to the effective `drvCfg`. The example STM32F4 board uses TIM3 CH1–3 on PB4, PB5 and PB0 for Hall A/B/C, TIM4 CH1/CH2 on PB6/7 and PB9 for Z. Verify pin assignments, polarity and electrical alignment against the actual board and motor before enabling a drive.

[Sys.cpp](@${fdBase}$@/ForgeDriveMC/PmsmControl/Sys.cpp) binds the selected sensor events to a static `PosHall` or `PosEncoder`. Select `OpenLoop` for `PosOpenLoop` without sensor peripherals. Each additional motor needs its own object, generated instances and event definitions forwarding to that object. The application supplies the binding at construction. No global sensor lookup or allocation occurs in the update path.

The default configuration uses six pole pairs, positive direction, Hall order 1, 5, 4, 6, 2, 3 and 4096 decoded counts per mechanical turn. The configured motor model sets the pole-pair count once. Change it only while idle. A change restarts estimation and clears references. The encoder then requires fresh electrical alignment. Change source, order, direction or resolution by constructing a new configuration with the previous instance stopped.

## Feedback and references

```cpp
// During commissioning, with the drive idle and the rotor at a known angle.
auto& position = *motor.position;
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

## Open loop and source changes

`PosOpenLoop::SetVelocity(omega_Q15)` accepts signed mechanical turns per second scaled by 32768. The application supplies the command directly to the concrete driver. The example starts idle at zero velocity. Each PWM notification integrates its supplied period using integer arithmetic and carries the fractional remainder across ticks and velocity changes. Zero holds phase. Mechanical position accumulates until signed overflow invalidates feedback. Electrical phase wraps by one turn after pole-pair scaling.

Synthetic feedback reports `measured == false`. It supplies an angle for torque mode. Speed and position regulation require measured motion. The application can explicitly initialize another driver, transfer the current position with `Reference` and phase with `Align` (accounting for any electrical offset), then call `motor.BindPosition(next)` while idle. The replacement must be ready and have matching pole pairs. The application owns both lifetimes, acquisition and the decision to switch.

## Estimation

Hall initialization uses the mapped sector midpoint. This gives a coarse electrical estimate with up to half a sector of uncertainty and no absolute mechanical reference. A valid adjacent transition establishes direction and the entry boundary. Two successive edges in the same direction give a period and speed from the native Hall capture in microseconds. An unknown interval, including a capture wrap at 65,536 µs, restarts period estimation. PWM interpolation advances at most one sector using that period. Reversal starts a new period measurement. A duplicate is ignored. Invalid states, discontinuous history and nonadjacent transitions invalidate the estimate.

After the configured timeout, normally 100 ms, Hall holds the last estimate and reports zero speed. This represents standstill or missing edges. A stationary signal alone cannot distinguish the two. Multiple edges between samples can conceal motion. The initial midpoint also limits the accuracy of relative mechanical displacement.

### Encoder resolution and velocity

`countsPerTurn` is the number of decoded counts per mechanical revolution. The default is 4096. For quadrature, multiply the number of A/B cycles by four. The position driver accepts every integer from six times the pole-pair count through 1,000,000 inclusive. It uses signed count accumulation and floors the mechanical position to Q31, including for negative travel. The 16-bit counter wraps independently of the mechanical turn.

PWM samples the counter every scan and extends the shortest signed difference across rollover. A difference of exactly 32768 is ambiguous and invalidates feedback. The acquisition period must be strictly below 32768 divided by the product of decoded counts per turn and maximum mechanical turns/s. At 4096 counts and 100 turns/s the limit is 80 ms. A missed interval can alias into a smaller count difference. The configured speed bound and actual signal rate must also suit the timer and input filter.

`velocityWindowTicks` selects 1–256 XTick periods per velocity estimate. The default is one. The driver divides net signed counts by the sum of the supplied periods, truncating toward zero in Q15. Velocity becomes ready on the first complete window and holds its previous value between updates. Reset discards partial windows. A reversal within a window contributes signed net motion. Position acquisition and index handling continue at their original cadence.

At 4 kHz the one-count velocity increment in turns/s is 4000 divided by the product of counts per turn and window length. At 4096 counts per turn the tradeoff is

| XTicks | Update interval | One count |
| ---: | ---: | ---: |
| 1 | 0.25 ms | 58.59 rpm |
| 16 | 4 ms | 3.66 rpm |
| 64 | 16 ms | 0.916 rpm |
| 256 | 64 ms | 0.229 rpm |

A longer window reduces count quantization at the expense of slower response. Keep the window short enough for the speed controller. The signed Q15 velocity and intermediate scaled count and time products must fit their integer representations. Overflow invalidates feedback.

## Execution and commutation

PWM calls `PwmTick(period_ns)` in all modes, including idle. XMC calls `XTick(period_ns)` and publishes one coherent mechanical sample. Hall interrupts process physical transitions, while encoder sector crossings are detected during sampling. The driver uses the existing recursive Host guard or saved STM32 interrupt mask for coupled state, including 64-bit values. Serialize lifecycle and calibration operations with control mode changes. Keep callbacks bounded and nonblocking.

`SetCommutation(callback, context)` enables events. Passing null disables delivery and clears pending work. Each event provides the entered electrical sector 0–5, direction ±1 and reference and delivery times on the PWM time axis. Hall reports the mapped sector at the transition. Encoder reports the final sector if one sample crosses several boundaries. No skipped intermediate events are replayed. FOC leaves delivery disabled.

Zero delay dispatches synchronously from the detecting context. For a nonzero encoder delay, the first PWM update reaching the requested interval delivers the event. A newer crossing replaces the pending event, including on reversal. A delay longer than every crossing interval can therefore suppress delivery indefinitely. Reset, disable and invalidation cancel pending delivery. Encoder delay changes also cancel pending delivery. Estimation continues independently.

The event timestamps use the PWM time axis. At 20–40 kHz one tick is 50–25 µs. Hall uses the native compare callback for nonzero delays up to 65,534 µs. Zero delivers immediately at the transition. A change applies on the next edge. Event timestamps reflect the latest PWM tick and can be equal for two events within one tick. Encoder detection adds up to one tick of sampling latency, followed by less than one tick of delay rounding. Interrupt latency, missed updates and clock drift add to these bounds.

## Control and verification

FOC and commissioning require electrical readiness. Speed and position control additionally require measured feedback and a velocity estimate. Position control requires a mechanical reference. Requests lacking these guarantees return `PmsmErr_ConfigNotAllowed`. Loss of required feedback returns the drive to idle and floats the bridge on the next PWM scan. No automatic restart follows recovery.

Host SIL supports `Model`. `PosModel` samples the simulated rotor at initialization and before each PWM scan. It converts mechanical angle and velocity directly to Q31 turns and Q15 turns per second. Electrical phase uses the model pole pairs and rotor offset. The controller receives referenced, aligned feedback from the simulated rotor, including its response to load. This mode bypasses sensor quantization and estimation. It requires no Hall or encoder peripheral and is unavailable on embedded targets.

The [SIL provider](@${fdBase}$@/ForgeDriveMC/PosDriver/PosDriverSIL.cpp) converts simulated rotor position into Hall states or decoded count increments before each scan. The simulation supplies known startup references for its encoder. The estimator receives the same driver events and reads as on STM32.

```sh
python3 tools/fd.py ForgeDriveMC build --device host
cmake --build ForgeDriveMC/build/host/debug --target PosDriverTests
ForgeDriveMC/build/host/debug/PosDriverTests
```

The [headless tests](@${fdBase}$@/ForgeDriveMC/PosDriver/test_PosDriver.cpp) exercise the selected source. Physical configurations run through generated Host drivers, the real motor model and a test bridge. The open-loop configuration checks signed integration, variable periods, wraparound and control-mode restrictions. Physical tests compare position, wrapped phase and speed against model quantities at 10 and −30 turns/s. These tests do not establish interrupt latency, target execution time or physical alignment.

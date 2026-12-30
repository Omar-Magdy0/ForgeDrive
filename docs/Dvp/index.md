# Dvp driver verification procedures

Dvp builds a standalone executable for one driver verification procedure. The same procedure runs against the Host or embedded [driver API](../fdlib/driver/index.md). A client advances the tests one step at a time over an ASCII byte stream.

| Task | Where to start |
|---|---|
| Run the first test | [Host walkthrough](#run-the-timer-procedure-on-host) |
| Select a device, change pins or supply a transport | [Build and configuration](Configuration.md) |
| Send commands or interpret a result | [ASCII protocol](Protocol.md) |
| Read the PC interface and its limits | [Client behavior](#client-behavior) and [recovery](Protocol.md#completeness-and-recovery) |
| Extend a procedure | [Execution model](#execution-model) and [Dvp.h](@${fdBase}$@/Dvp/Dvp.h) |
| Review a design choice | [Architecture decisions](#architecture-decisions) |

## Run the Timer procedure on Host

From the repository root, use the [build prerequisites](../Build.md) and install standalone Asio headers for Host Usbxch. With the default build root, run these commands in one terminal.

```sh
python3 tools/fd.py Dvp build --device host --procedure Timer
./Dvp/build/host/Timer/debug/dvp_Timer
```

The [Host Usbxch backend](../fdlib/driver/Host/Host.md#usbxch) listens on TCP port 5001 on loopback. Run one instance at a time. Send `G3` followed by `G1` over the socket to inspect the first exchange. See the [protocol reference](Protocol.md#reports) for the counted replies. Stop the Host process with Ctrl+C.

## Client behavior

Run [DvpBench](../DvpBench/index.md) with `python3 tools/fd.py DvpBench run` against the TCP procedure. It validates both completion counts and advances automatically when all observations are available.

## What each procedure verifies

| Procedure | Steps and acceptance criteria | Limits |
|---|---|---|
| [Adc](@${fdBase}$@/Dvp/Pcd/Pcd_Adc.cpp) | Two steps check reference scaling and repeated three-channel acquisition. Host injects zero, midpoint and full-scale codes. | STM32 checks completion and voltage bounds on ADC1 channels 0–2. Apply known voltages for physical accuracy checks. |
| [Gpio](@${fdBase}$@/Dvp/Pcd/Pcd_Gpio.cpp) | Levels checks initial output and writes. Edges checks two both-edge, one rising and one falling callback, with no replay after masking. Host injects the output level into all inputs. | Connect PB8 to PB5, PB6 and PB7 on a suitable test fixture. The procedure drives PB8 and reads the three inputs. |
| [Hall](@${fdBase}$@/Dvp/Pcd/Pcd_Hall.cpp) | Arm checks state 1. Transitions checks 15 changes and zero errors. Host injects duplicates and checks masking. | Set PB4, PB5 and PB0 (A, B, C) to state 1 before Arm. Between steps apply 5, 4, 6, 2, 3, 1, 3, 2, 6, 4, 5, 1, 0, 7, 1. Use 10 ms spacing (±100 µs) and wait for the last 1 ms commutation before Transitions. The target checks capture intervals and one commutation per edge. Change multiple bits together. |
| [Encoder](@${fdBase}$@/Dvp/Pcd/Pcd_Encoder.cpp) | Arm establishes 65534. Forward checks rollover and index at 2. Reverse checks underflow, one delivered index and zero reference. | Start with PA0/PA1 low. After Arm apply one forward cycle and pulse PB5. After Forward apply one reverse cycle and pulse PB5 again with delivery disabled. |
| [Timer](@${fdBase}$@/Dvp/Pcd/Pcd_Timer.cpp) | The first six steps measure callback frequency over at least 100 driver milliseconds with 5% tolerance. Init requests 2000 Hz, Frequency changes to 1000 Hz, PeriodNs requests 2 ms and rejected zero and out-of-range requests preserve 500 Hz. Stop allows one pending callback over the next 100 ms. Restart checks 500 Hz again. Channels checks PWM compare readback on channel 1, 500 Hz matches on channel 3 and zero callbacks from disabled channel events. | The selected [timer](../fdlib/driver/STM32/STM32.md#timer) must support all three rates and the default mixed channel assignment. |
| [Mc3p](@${fdBase}$@/Dvp/Pcd/Pcd_Mc3p.cpp) | 25 steps cover scaling, initialization, phase commands, duty limits, PWM frequency and per-phase duty, six trap and six SVM sectors, invalid sectors, zero vector, float, PWM reconfiguration, compensation, background conversion and offset calibration. | The default two-inline fixture measures U and W currents and reconstructs V. Host checks simulated outputs. STM32 requires external output observations and matching sensor inputs. |

The PWM steps hold all three phases in high-side PWM until the next step or abort. Measure the active pulse width divided by the full period on each high-side output. On STM32, send the four observations to DvpBench after `REND 0` as `R1` in Hz and `R2` through `R4` in percent for U, V and W. The frequency tolerance is 1% and each duty tolerance is one percentage point.

| Step | Frequency | U | V | W |
|---|---:|---:|---:|---:|
| 20 InitialPwm | 10000 Hz | 25% | 50% | 75% |
| 22 ReconfiguredPwm | 20000 Hz | 75% | 50% | 25% |

Host reports the simulated frequency from the scheduled scan interval and the duties from the clamped phase commands. Mc3p uses unity counts-to-Q15 coefficients for scan routing after the two scale round trips. The host schedules scans at the configured PWM rate and uses [raw input fixtures](Protocol.md#host-mc3p-inputs). The procedure times out after 100 driver milliseconds without a requested scan. Cleanup floats initialized phases and cancels host scan delivery.

Record the device, configuration, build report and replies together. Host execution checks the modeled behavior. Verify peripheral routing, clock rates and interrupt delivery on the target using the [verification workflow](../Verification.md).

## Execution model

[Dvp.cpp](@${fdBase}$@/Dvp/Dvp.cpp) initializes the drivers, starts a 1 ms [SysTick producer](../fdlib/driver/Drv.md#systick), initializes I/O and calls `PcdInit()`. The foreground loop processes at most one complete input line before calling `PcdLoop(testIdx)` for active tests. Callbacks can run during a step. Timer counts events atomically and leaves reporting to the foreground.

Index zero is inactive. The command handler owns progression. Define consecutive test indices starting at one and a final `Terminal` enumerator. Use those names in `PcdLoop` and return the procedure identifier and count from `PcdInit()`, for example `return {"Timer", Terminal - 1};`. The same sequence defines the advertised count and the terminal case.

- Dispatch with `switch (idx)`. Inside each case, `if (TEST("Name"))` announces entry and resets expectation numbering once. Declare expectations on entry and close them with `EEND()`. Work outside the block runs on each active pass.
- Send observations as available. Call `REND()` once after the final DUT report, including for an empty test. A closing `REND` or `ERR` leaves the index active until another command changes it. Timer checks elapsed time on each pass so abort can interrupt the measurement.
- Release resources at the next entry when their lifetime ends. Call `END()` in the terminal case. Abort, reset and completion clear both test indices, close declarations and call `PcdDeinit()`. Cleanup must handle idle and partially initialized states.
- Only startup and reset call `PcdInit()`. Start each desktop run with `G3` to obtain the procedure identifier and count. `PcdCommand(uint32_t)` handles commands outside the common set, including [optional stimuli](Protocol.md#optional-stimulus-injection). See [completeness and recovery](Protocol.md#completeness-and-recovery).

To add a procedure, follow the `Dvp/Pcd/Pcd_<Name>.cpp` convention and implement the four hooks declared in [Dvp.h](@${fdBase}$@/Dvp/Dvp.h). Supply the matching [driver configuration](Configuration.md#configuration-sections). Keep hardware bindings in configuration and use the generated `Dut` interface in the procedure. Follow the [platform ownership decision](../fdlib/driver/adr/PlatformOwnership.md) for backend differences.

## Host checks

The repository debug suite covers fdlib separately. Run the Dvp checks below from the repository root. After building Host Timer, run the PC tests and link the reporting checks against the generated driver library. Rename the firmware entry point only in the test object.

```sh
python3 -m unittest discover -s tools -p test_tools.py -k testDvpCommands
python3 tools/fd.py Dvp build --device host --procedure Mc3p --transport Dvp/platform/host/Stdio.cpp
python3 Dvp/test_stimulus.py
g++ -std=c++20 -IDvp -IDvp/build/host/Timer/debug/FdDrv -Ifdlib/fd -Dmain=DvpMain -c Dvp/Dvp.cpp -o /tmp/dvp-main.o
g++ -std=c++20 Dvp/test_reporting.cpp /tmp/dvp-main.o Dvp/build/host/Timer/debug/FdDrv/libfd_drv.a -pthread -o /tmp/dvp-reporting
/tmp/dvp-reporting
```

The CLI test checks build command planning. The stdio tests check stimulus validation, scan results and both PWM steps. The C++ checks use a substitute procedure and in-memory output to exercise reporting and progression. Rebuild with the default transport for TCP sessions.

## Architecture decisions

| Decision | Question |
|---|---|
| [Procedure builds](adr/ProcedureBuild.md) | Why does each procedure have its own executable and generated drivers? |
| [Configuration and instance names](adr/Configuration.md) | What can a board change while keeping the same procedure source? |
| [Platform integration](adr/PlatformIntegration.md) | Who supplies the native driver and the Host behavior? |
| [Test progression](adr/Progression.md) | Who advances the index and when can an abort take effect? |
| [Transport and timing](adr/Transport.md) | Which operations belong to the backend and which are shared? |

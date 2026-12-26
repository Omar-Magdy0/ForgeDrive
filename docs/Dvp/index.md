# Dvp driver verification procedures

Dvp builds a standalone executable for one driver verification procedure. The same procedure runs against the Host or embedded [driver API](../fdlib/driver/index.md). A client advances the tests one step at a time over an ASCII byte stream.

| Task | Where to start |
|---|---|
| Run the first test | [Host walkthrough](#run-the-timer-procedure-on-host) |
| Select a device, change pins or supply a transport | [Build and configuration](Configuration.md) |
| Send commands or interpret a result | [ASCII protocol](Protocol.md) |
| Extend a procedure | [Execution model](#execution-model) and [Dvp.h](@${fdBase}$@/Dvp/Dvp.h) |
| Review a design choice | [Architecture decisions](#architecture-decisions) |

## Run the Timer procedure on Host

From the repository root, use the [build prerequisites](../Build.md) and install standalone Asio headers for Host Usbxch. With the default build root, run these commands in one terminal.

```sh
python3 tools/fd.py Dvp build --device host --procedure Timer
./Dvp/build/host/Timer/debug/dvp_Timer
```

The [Host Usbxch backend](../fdlib/driver/Host/Host.md#usbxch) listens on TCP port 5001 on loopback. Run one instance at a time. In a second terminal, run the PC verifier from index zero.

```sh
python3 Dvp/verify.py
```

The verifier sends one step at a time and prints a verdict per expectation. It returns zero after `END` if every check passed. Stop the Host process with Ctrl+C. See the [protocol reference](Protocol.md) for abort and reset.

For another byte stream, call `read_step(stream, test_idx, measure)` in [verify.py](@${fdBase}$@/Dvp/verify.py) after sending `G1`. Supply a binary stream with `readline(size)` and a callback accepting the test name, expectation index, name and expected value. Return the observed text in wire format. The CLI uses keyboard input for missing reports. The verifier compares decimal values, applies the optional absolute tolerance sent with each expectation, checks inclusive `>=` bounds and compares other text exactly.

## What each procedure verifies

| Procedure | Steps and acceptance criteria | Limits |
|---|---|---|
| [Timer](@${fdBase}$@/Dvp/Pcd/Pcd_Timer.cpp) | Step 1 requests 2000 Hz, enables the timer for 10 driver milliseconds, then disables it. At least two period callbacks must arrive. Step 2 ends the procedure. | This checks callback delivery. Measure frequency and jitter separately. The [STM32 Timer issue](../fdlib/driver/STM32/STM32.md#timer) can prevent callbacks on the default TIM2 and other timers. |
| [Mc3p](@${fdBase}$@/Dvp/Pcd/Pcd_Mc3p.cpp) | Steps 1 and 2 check bus voltage and current scaling. Each round trip must recover gain 1 within 0.0003 and offset 0.5 V within 0.0005 V. An unexpected scan flags an error. Step 3 ends the procedure. | Tests [scale computation and storage](../fdlib/driver/Mc3p.md#units-and-scaling). The procedure does not start PWM or ADC conversions. |

Record the device, configuration, build report and replies together. Host execution checks the modeled behavior. Verify peripheral routing, clock rates and interrupt delivery on the target using the [verification workflow](../Verification.md).

## Execution model

[Dvp.cpp](@${fdBase}$@/Dvp/Dvp.cpp) initializes the drivers, starts a 1 ms [SysTick producer](../fdlib/driver/Drv.md#systick), initializes I/O and calls `PcdInit()`. The foreground loop processes at most one complete input line before calling `PcdLoop(testIdx)` for active tests. Callbacks can run during a step. Timer counts events atomically and leaves reporting to the foreground.

Index zero is inactive. The command handler owns progression. Dispatch with `switch (idx)` in `PcdLoop`. Inside each case, `if (TEST("Name"))` announces entry and resets expectation numbering once. Work outside that block runs on each active pass. Release resources at the next entry when their lifetime ends. Call `END()` after the last case. Abort, reset and completion stop dispatch and call `PcdDeinit()`, which must handle idle and partially initialized states. Timer disables an active measurement there. Mc3p starts no peripherals and clears its scan flag. `PcdCommand(uint32_t)` handles commands outside the common set. Timer checks elapsed time on each pass so abort can interrupt the measurement.

To add a procedure, follow the `Dvp/Pcd/Pcd_<Name>.cpp` convention and implement the four hooks declared in [Dvp.h](@${fdBase}$@/Dvp/Dvp.h). Supply the matching [driver configuration](Configuration.md#configuration-sections). Keep hardware bindings in configuration and use the generated `Dut` interface in the procedure. Follow the [platform ownership decision](../fdlib/driver/adr/PlatformOwnership.md) for backend differences.

## Host checks

After building Host Timer, run the PC tests and link the reporting checks against the generated driver library. Rename the firmware entry point only in the test object.

```sh
python3 -m unittest Dvp.test_verify
g++ -std=c++20 -IDvp -IDvp/build/host/Timer/debug/FdDrv -Ifdlib/fd -Dmain=DvpMain -c Dvp/Dvp.cpp -o /tmp/dvp-main.o
g++ -std=c++20 Dvp/test_reporting.cpp /tmp/dvp-main.o Dvp/build/host/Timer/debug/FdDrv/libfd_drv.a -pthread -o /tmp/dvp-reporting
/tmp/dvp-reporting
```

## Architecture decisions

| Decision | Question |
|---|---|
| [Procedure builds](adr/ProcedureBuild.md) | Why does each procedure have its own executable and generated drivers? |
| [Configuration and instance names](adr/Configuration.md) | What can a board change while keeping the same procedure source? |
| [Platform integration](adr/PlatformIntegration.md) | Who supplies the native driver and the Host behavior? |
| [Test progression](adr/Progression.md) | Who advances the index and when can an abort take effect? |
| [Transport and timing](adr/Transport.md) | Which operations belong to the backend and which are shared? |

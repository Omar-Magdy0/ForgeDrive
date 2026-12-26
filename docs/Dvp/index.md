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

The [Host Usbxch backend](../fdlib/driver/Host/Host.md#usbxch) listens on TCP port 5001 on loopback. Run one instance at a time. In a second terminal, run the PC verifier.

```sh
python3 Dvp/verify.py
```

The verifier resets the procedure, reads its test count and sends one step at a time. It prints a verdict per expectation and returns zero after the expected `END` if every check passed. Stop the Host process with Ctrl+C. See the [protocol reference](Protocol.md) for abort and reset.

## Client behavior

The current CLI connects to loopback only. Use `--port` to change the port. It uses a three-second socket timeout, sends `G3` before the first `G1` and checks sequential indices against the count. It continues after a failed comparison and exits with status one for any failed check. An early `END` raises an incomplete-procedure error. Protocol errors, socket failures and interrupted input propagate as exceptions without an automatic abort.

For another byte stream, use [verify.py](@${fdBase}$@/Dvp/verify.py). Send `G3` and call `read_count(stream)`. After each `G1`, call `read_step(stream, test_idx, measure, test_count)` with the next index, starting at one. Expect `END` at count plus one. Supply a binary stream with `readline(size)` and a callback accepting the test name, expectation index, name and expected value. Return the observed text in wire format. The CLI uses keyboard input for missing reports. The verifier compares decimal values, applies the optional absolute tolerance sent with each expectation, checks inclusive `>=` bounds and compares other text exactly.

The caller owns transmission, deadlines and session recovery. `read_step` returns `None` for the expected `END` or `(test_name, results)` with a fresh dictionary keyed by expectation index. Each entry contains `(name, expected, observed, passed)`. The callback and result omit the tolerance field. Preserve the original lines if a record needs the transmitted limits. The CLI prints results to standard output and has no persistent report format.

## What each procedure verifies

| Procedure | Steps and acceptance criteria | Limits |
|---|---|---|
| [Timer](@${fdBase}$@/Dvp/Pcd/Pcd_Timer.cpp) | Step 1 requests 2000 Hz, enables the timer for 10 driver milliseconds, then disables it. At least two period callbacks must arrive. Step 2 ends the procedure. | This checks callback delivery. Measure frequency and jitter separately. The [STM32 Timer issue](../fdlib/driver/STM32/STM32.md#timer) can prevent callbacks on the default TIM2 and other timers. |
| [Mc3p](@${fdBase}$@/Dvp/Pcd/Pcd_Mc3p.cpp) | Steps 1 and 2 check bus voltage and current scaling. Each round trip requests gain 1 with tolerance 0.0003 and offset 0.5 V with tolerance 0.0005 V. The PC uses the [serialized limits](Protocol.md#reports). An unexpected scan flags an error. Step 3 ends the procedure. | Tests [scale computation and storage](../fdlib/driver/Mc3p.md#units-and-scaling). The procedure does not start PWM or ADC conversions. |

Timer clears its atomic count on entry and samples it after disabling the timer. The generated Host callback can still deliver a previously scheduled event after disable. A quick restart can therefore include an earlier event. The count alone cannot establish the exact measurement window. Timer ignores the driver return values from initialization and enable calls.

Mc3p checks the scan flag after reporting both readings. An unexpected scan produces `ERR Unexpected scan` instead of the closing `REND`. The flag persists across the two steps until cleanup. Cleanup clears the flag and leaves the written coefficients in place.

Record the device, configuration, build report and replies together. Host execution checks the modeled behavior. Verify peripheral routing, clock rates and interrupt delivery on the target using the [verification workflow](../Verification.md).

## Execution model

[Dvp.cpp](@${fdBase}$@/Dvp/Dvp.cpp) initializes the drivers, starts a 1 ms [SysTick producer](../fdlib/driver/Drv.md#systick), initializes I/O and calls `PcdInit()`. The foreground loop processes at most one complete input line before calling `PcdLoop(testIdx)` for active tests. Callbacks can run during a step. Timer counts events atomically and leaves reporting to the foreground.

Index zero is inactive. The command handler owns progression. Define consecutive test indices starting at one and a final `Terminal` enumerator. Use those names in `PcdLoop` and return `Terminal - 1` from `PcdInit()`. The same sequence defines the advertised count and the terminal case.

- Dispatch with `switch (idx)`. Inside each case, `if (TEST("Name"))` announces entry and resets expectation numbering once. Declare expectations on entry and close them with `EEND()`. Work outside the block runs on each active pass.
- Send observations as available. Call `REND()` once after the final DUT report, including for an empty test. A closing `REND` or `ERR` leaves the index active until another command changes it. Timer checks elapsed time on each pass so abort can interrupt the measurement.
- Release resources at the next entry when their lifetime ends. Call `END()` in the terminal case. Abort, reset and completion clear both test indices, close declarations and call `PcdDeinit()`. Cleanup must handle idle and partially initialized states.
- Only startup and reset call `PcdInit()`. Start each desktop run with `G3` to obtain the count. `PcdCommand(uint32_t)` handles commands outside the common set. See [completeness and recovery](Protocol.md#completeness-and-recovery).

To add a procedure, follow the `Dvp/Pcd/Pcd_<Name>.cpp` convention and implement the four hooks declared in [Dvp.h](@${fdBase}$@/Dvp/Dvp.h). Supply the matching [driver configuration](Configuration.md#configuration-sections). Keep hardware bindings in configuration and use the generated `Dut` interface in the procedure. Follow the [platform ownership decision](../fdlib/driver/adr/PlatformOwnership.md) for backend differences.

## Host checks

The repository debug suite covers fdlib separately. Run the Dvp checks below from the repository root. After building Host Timer, run the PC tests and link the reporting checks against the generated driver library. Rename the firmware entry point only in the test object.

```sh
python3 -m unittest discover -s tools -p test_tools.py -k testDvpCommands
python3 -m unittest Dvp.test_verify
g++ -std=c++20 -IDvp -IDvp/build/host/Timer/debug/FdDrv -Ifdlib/fd -Dmain=DvpMain -c Dvp/Dvp.cpp -o /tmp/dvp-main.o
g++ -std=c++20 Dvp/test_reporting.cpp /tmp/dvp-main.o Dvp/build/host/Timer/debug/FdDrv/libfd_drv.a -pthread -o /tmp/dvp-reporting
/tmp/dvp-reporting
```

The CLI test checks build command planning. The Python tests use simulated replies. The C++ checks use a substitute procedure and in-memory output to exercise reporting and progression. Run the [Host walkthrough](#run-the-timer-procedure-on-host) for actual socket exchanges. For Mc3p substitute `Mc3p` for `Timer` in the build command and executable path.

## Architecture decisions

| Decision | Question |
|---|---|
| [Procedure builds](adr/ProcedureBuild.md) | Why does each procedure have its own executable and generated drivers? |
| [Configuration and instance names](adr/Configuration.md) | What can a board change while keeping the same procedure source? |
| [Platform integration](adr/PlatformIntegration.md) | Who supplies the native driver and the Host behavior? |
| [Test progression](adr/Progression.md) | Who advances the index and when can an abort take effect? |
| [Transport and timing](adr/Transport.md) | Which operations belong to the backend and which are shared? |

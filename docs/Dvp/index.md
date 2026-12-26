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

The [Host Usbxch backend](../fdlib/driver/Host/Host.md#usbxch) listens on TCP port 5001 on loopback. Run one instance at a time. In a second terminal, check the initial index, run the test and step once more to finish.

```sh
python3 - <<'PY'
import socket

with socket.create_connection(("127.0.0.1", 5001), timeout=3) as client:
    client.sendall(b"G2\nG1\nG1\n")
    with client.makefile("rb") as replies:
        for expected in (b"S0", b"OK", b"OK", b"T1 TimerPeriod", b"E1 periods >=2", b"OK", b"OK", b"END"):
            line = replies.readline()
            if line != expected + b"\n":
                raise SystemExit(f"Expected {expected!r}, received {line!r}")
            print(expected.decode())
PY
```

The first `OK` after each `G1` acknowledges the step. Check the subsequent result separately. Stop the Host process with Ctrl+C after the session. The [protocol reference](Protocol.md) covers errors, abort and reset.

## What each procedure verifies

| Procedure | Steps and acceptance criteria | Limits |
|---|---|---|
| [Timer](@${fdBase}$@/Dvp/Pcd/Pcd_Timer.cpp) | Step 1 requests 2000 Hz, enables the timer for a driver delay of 10 ms, then disables it. At least two period callbacks must arrive. Step 2 ends the procedure. | This checks callback delivery. Measure frequency and jitter separately. The [STM32 Timer issue](../fdlib/driver/STM32/STM32.md#timer) can prevent callbacks on the default TIM2 and other timers. |
| [Mc3p](@${fdBase}$@/Dvp/Pcd/Pcd_Mc3p.cpp) | Steps 1 and 2 check bus voltage and current scaling. Each round trip must recover gain 1 within 0.0003 and offset 0.5 V within 0.0005 V. An unexpected scan flags an error. Step 3 ends the procedure. | Tests [scale computation and storage](../fdlib/driver/Mc3p.md#units-and-scaling). The procedure does not start PWM or ADC conversions. |

Record the device, configuration, build report and replies together. Host execution checks the modeled behavior. Verify peripheral routing, clock rates and interrupt delivery on the target using the [verification workflow](../Verification.md).

## Execution model

[Dvp.cpp](@${fdBase}$@/Dvp/Dvp.cpp) initializes the drivers, starts a 1 ms [SysTick producer](../fdlib/driver/Drv.md#systick), initializes I/O and calls `PcdInit()`. The foreground loop processes at most one complete input line before calling `PcdLoop(testIdx)`. Callbacks can run during a step. Timer counts events atomically and leaves reporting to the foreground.

Index zero is inactive. The command handler owns progression. A procedure checks the index on every pass, uses `TEST` to mark the current step, emits expectations and a result, and calls `END()` when stepped past its last test. `PcdCommand(uint32_t)` handles commands outside the common set. An abort queued during a blocking step takes effect when foreground processing resumes.

To add a procedure, follow the `Dvp/Pcd/Pcd_<Name>.cpp` convention and implement the three hooks declared in [Dvp.h](@${fdBase}$@/Dvp/Dvp.h). Supply the matching [driver configuration](Configuration.md#configuration-sections). Keep hardware bindings in configuration and use the generated `Dut` interface in the procedure. Follow the [platform ownership decision](../fdlib/driver/adr/PlatformOwnership.md) for backend differences.

## Architecture decisions

| Decision | Question |
|---|---|
| [Procedure builds](adr/ProcedureBuild.md) | Why does each procedure have its own executable and generated drivers? |
| [Configuration and instance names](adr/Configuration.md) | What can a board change while keeping the same procedure source? |
| [Platform integration](adr/PlatformIntegration.md) | Who supplies the native driver and the Host behavior? |
| [Test progression](adr/Progression.md) | Who advances the index and when can an abort take effect? |
| [Transport and timing](adr/Transport.md) | Which operations belong to the backend and which are shared? |

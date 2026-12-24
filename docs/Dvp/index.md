# Driver verification procedures

Dvp runs a generated [driver](../fdlib/driver/index.md) instance or an explicit integration scenario in a dedicated executable. The device under test (DUT) owns the operation sequence and declares expectations. The PC collects observations, evaluates acceptance and writes reports. Start with Host to check both endpoints without a board.

| Procedure | Build targets | Host evidence | STM32 scope |
|---|---|---|---|
| [Timer](Timer.md) | `dvp_timer2`, `dvp_timer3` | Simulated callback cadence | Callback counts against the local tick |
| [USB](Usb.md) | `dvp_usb` | Control stream over simulated Usbxch | Control stream over USB FS |
| [MC3P](Mc3p.md) | `dvp_mc3p` | Commands and scaling with a stub bridge | Same checks with a stub bridge |

Follow [driver platform ownership](../fdlib/driver/adr/PlatformOwnership.md) when adding a procedure or resolving a backend gap. See the [wire protocol and API](Protocol.md), [target isolation](adr/Isolation.md) and [transport and lifecycle decision](adr/Lifecycle.md).

## Host

Run from the repository root with the [build prerequisites](../Build.md), Python 3.12+, Jinja2, Ninja, CMake 3.25+, a C++20 compiler and standalone Asio headers. The [Usbxch simulator](../fdlib/driver/Host/Host.md#usbxch) listens on TCP 127.0.0.1 port 5001. Run one session at a time.

Build and start the procedure in the first terminal.

```sh
python3 tools/fd.py Dvp build --device host
./Dvp/build/host/debug/bin/dvp_timer2
```

In a second terminal, connect the verifier.

```sh
python3 tools/fd.py Dvp run --host --firmware dvp_timer2
```

Start a fresh executable for every session, just as you would reset a board. The verifier connects to the running device and sends START. Both endpoints use the same prompts, sample evaluation, STEP and ABORT commands, and [reports](#reports). The optional `--firmware` label records the identity you supply. Check the BEGIN code to confirm the running procedure.

For offline checks run `ctest --test-dir Dvp/build/host/debug -V`. These exercise the transport wrapper and [verifier](@${fdBase}$@/Dvp/test_verify.py) with simulated peers. They leave procedure startup and selection to the operator. Install pyserial to include the pseudo-terminal test.

## Generation and compilation

[The project entry point](@${fdBase}$@/tools/Dvp.py) is available through `python3 tools/fd.py Dvp --help` and uses the [shared runner](@${fdBase}$@/tools/project.py). A build runs generation, configuration and compilation in order. Host Debug is the default. Append `--target dvp_NAME` to compile one binary. Generation prepares all registered driver trees for the selected device. To run stages separately, use a dedicated build directory.

```sh
.venv/bin/python Dvp/generate.py --device host --build Dvp/build/manual
cmake -S Dvp -B Dvp/build/manual -G Ninja -DDEVICE=host -DCMAKE_BUILD_TYPE=Debug
cmake --build Dvp/build/manual
```

[Generation](@${fdBase}$@/Dvp/generate.py) owns the disposable `generated/` directory. Each procedure gets a configuration file, a private driver tree and a `.fd_manifest` listing device, files and diagnostics. [CMake](@${fdBase}$@/Dvp/CMakeLists.txt) consumes a common toolchain and generated target list. Regenerate after changing configurations or templates. Serialize operations on each build directory. With `FD_BUILD_ROOT`, the runner uses `$FD_BUILD_ROOT/dvp/<device>/<mode>`. Build records live in `.fd/runs/<run-id>/`.

## Startup and transport ownership

[Every executable](@${fdBase}$@/Dvp/Dvp.cpp) calls [FdDrv_Init(&DRV) and FdDrv_CCntInit()](../fdlib/driver/Drv.md) once. The [generation step](@${fdBase}$@/Dvp/generate.py) selects [SysTick](../fdlib/driver/Drv.md#systick) for every procedure. Dvp calls `FdDrv_SysTickInit(1)` before transport initialization. Its `FdDrv_OnSysTick` handler passes the elapsed milliseconds to `FdDrv_IncTick`. After the session Dvp stops SysTick and deinitializes the counter. The generated driver owns system setup. Procedures initialize only their additional resources and supply required callbacks or mocks.

**All platforms use Usbxch.** The [binding](@${fdBase}$@/Dvp/Transport/Usb.h) wraps `Fd::Link` with [driver tick timing](Protocol.md#generated-driver-adapter). [Generation inputs](@${fdBase}$@/Dvp/Transport/usbxch.py) reserve one Link instance. The USB procedure reuses that instance. A conflicting second configuration is rejected.

The runner passes `--transport` through generation and CMake. Rebuild to change the transport. For direct builds pass the selection to both `generate.py --transport NAME` and `cmake -DDVP_TRANSPORT=NAME`. CMake checks it against the generated selection. Usbxch is currently the only supported selection.

## STM32F401xC

```sh
python3 tools/fd.py Dvp build --device stm32f401xc --release
python3 tools/fd.py Dvp build --device stm32f401xc --debug --transport usbxch
```

The GNU Arm build emits one ELF per procedure in `Dvp/build/stm32f401xc/<mode>/bin/` and separate link maps one directory above. The generated driver binds the [SysTick vector](../fdlib/driver/STM32/STM32.md#drv) and the [generated clock setup](@${fdBase}$@/fdlib/driver/stm32/System.c) assumes a 25 MHz HSE. A missing oscillator can stall initialization.

Reserve USB FS, PA11 (DM) and PA12 (DP). Connect a USB FS data cable to an isolated board with power stages disconnected or independently disabled. Deployment requires separate authorization. The PC needs PyUSB, a libusb backend and access to the device. After deployment and reset, run the verifier. Use the [USB procedure helper](Usb.md) for automatic payload checking.

```sh
python3 -m pip install pyusb
python3 tools/fd.py Dvp run --usb
```

The PC expects one device with test VID/PID `ffff:0002` and product `Dvp USB`. Use an authorized identifier outside the isolated bench. The USB backend selects the configuration and exchanges bytes on bulk OUT 0x01 and IN 0x81. This replaces the earlier direct USART builds. The PC still supports serial peers via `--port`. Firmware UART and RTT bindings await corresponding fdlib driver implementations.

Use a fresh reset per session. The verifier never generates, compiles or flashes firmware. Supply `--firmware` with the deployed image identity and check the procedure code before accepting results.

## Add a procedure

1. Create `Dvp/<Family>/config.py` with `procedures(device, transport)` yielding unique name, procedure code and FDGEN configuration dictionary per target. Omit unsupported devices. Configuration modules are executable, trusted inputs.
2. In that folder, provide `Sources.cmake` to attach private sources and dependencies to `${target}`. The project links the private [generated library](adr/Isolation.md) and inherits its include directories and compile definitions. Implement [Dvp::Run](Protocol.md#implementation-boundaries), including cleanup on every exit.
3. Keep observers, mocks and tests in the same folder. Include `__init__.py` for unittest discovery. Document the resource map, acceptance criteria, recovery and evidence limits on a procedure page linked above.
4. For a new transport, bind its generated driver to the [static transport API](Protocol.md#implementation-boundaries). Supply its generation inputs and extend [build selection](@${fdBase}$@/Dvp/Transport/Select.cmake) and the runner options. Keep protocol framing independent of the peripheral under test.

## Reports

[verify.py](@${fdBase}$@/Dvp/verify.py) creates a fresh `.fd/dvp/<UTC timestamp>/` or the new directory supplied by `--output`. Keep the three files together.

| File | Evidence |
|---|---|
| `verification.xml` | One JUnit case per declared expectation. Interrupted sessions add a session error and mark unevaluated cases skipped. |
| `transcript.log` | Commands, received lines, measurements and decisions in order. |
| `result.json` | UTC time, local Git revision when available, endpoint, supplied firmware identity, procedure, completion flag and individual results. The local revision cannot attest the flashed image. |

Exit 0 requires END and all passes. Exit 1 indicates a completed procedure with failures or skips. Failures take precedence over skips. Exit 2 indicates an error or incomplete session. Review the reason before starting again.

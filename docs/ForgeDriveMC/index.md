# ForgeDriveMC runtime

Start with [main.cpp](@${fdBase}$@/ForgeDriveMC/main.cpp) for startup and [Sys.cpp](@${fdBase}$@/ForgeDriveMC/PmsmControl/Sys.cpp) for control initialization, callbacks, task creation and rates. Use the [repository map](../Architecture.md) for project boundaries.

```mermaid
flowchart LR
  ADC[Sync scan] --> PWM[PwmLoop]
  Timer[XMC timer] --> XMC[XmcLoop]
  XMC -->|FOC setpoints| PWM
  PWM --> P[PWM ring]
  XMC --> X[XMC ring]
  P --> L[lcom]
  X --> L
  L -->|DAQ and replies| TX[ABF transmit]
  RX[ABF receive] --> L
  L --> RPC[RPC callbacks]
  RPC -->|reply| L
  C[ctrl task] --> T[TaskLoop]
```

## Trace a control change

1. Check mode dispatch in [PmsmControl.cpp](@${fdBase}$@/ForgeDriveMC/PmsmControl/PmsmControl.cpp). Follow the selected mode into [FOC](@${fdBase}$@/ForgeDriveMC/PmsmControl/PmsmControlFoc.cpp) or [Scomm tuning and parameter identification](@${fdBase}$@/ForgeDriveMC/PmsmControl/PmsmControlScomm.cpp).
2. In FOC, XMC updates position feedback and derives current references according to the active mode. Position updates use a divider. The PWM loop transforms measured currents, checks faults, runs current control and produces modulation. Follow early returns when investigating stale telemetry.
3. The sampling callbacks push after each loop returns. PWM records the explicit PWM counter. XMC uses the codec's implicit counter. Use the stream's rate and synchronization data when correlating samples across streams.

## Timing and deployment

The initial configuration uses 20 kHz PWM and 4 kHz XMC. Check the applied configuration for runtime rates. The requested task periods are 1 ms for communication and 5 ms for control. DrainDaq budgets up to 12 processing attempts per pass. A call may return None while waiting for samples. Two consecutive idle results, a pending write or an error end the pass early.

Both targets call FdDrv_Init and FdDrv_CCntInit before application setup. The generated drivers resolve device behavior. The application calls platform_init before Sys::init and platform_run afterward. The [Host launcher](@${fdBase}$@/ForgeDriveMC/platform/host/platform.cpp) keeps the simulation UI on the main thread and runs FreeRTOS on a worker. The [STM32 launcher](@${fdBase}$@/ForgeDriveMC/platform/STM32/platform.c) starts FreeRTOS directly.

### SIL visualization

The [host MC3P provider](@${fdBase}$@/ForgeDriveMC/platform/host/Mc3p.cpp) captures one row after each motor step. [SilScope](@${fdBase}$@/ForgeDriveMC/platform/host/SilScope.cpp) rounds simulation seconds to microseconds and supplies all 27 signals to a shared [rtplot group](../../fdlib/util/rtplot/README.md). Simulation timestamps advance trigger deadlines. Pausing the simulation stops both timeouts. A separate publisher runs approximately every 16 ms of host time. The main thread draws the [dashboard](@${fdBase}$@/ForgeDriveMC/platform/host/SilGui.cpp) from published frames. Pause holds the waveform while simulation, acquisition and the 1,000-step dashboard summary continue.

The initial view shows phase currents, line-to-neutral voltages and torque. Use Signals to select ground, line-to-line, filtered neutral, EMF, alpha/beta or d/q traces. Auto starts on rising Ia at 2 A with 1 A hysteresis and a 10 ms pre-trigger plus 40 ms post-trigger window. A clock rewind or step-size change clears history and pending captures. The next GUI pass clears the old display and restores live limits.

For the host Debug regression check, build the host application, then run `cmake --build ForgeDriveMC/build/host/debug --target SilScopeTests` and `ForgeDriveMC/build/host/debug/SilScopeTests`. The test steps the real motor model with controlled inputs and uses headless ImGui and ImPlot contexts.

### SIL recording

The [host recorder](@${fdBase}$@/ForgeDriveMC/platform/host/SilLogger.cpp) uses [HdfUtil](../fdlib/HdfUtil.md) independently of the plot. Host builds discover HDF5 C++ by default. Set `FD_SIL_HDF=OFF` to disable recording. When HDF5 is unavailable the dashboard indicates that recording is disabled. The motor model and scope tests build without HDF5.

Save opens a recording after overwrite confirmation. The simulation producer captures the first completed step and a matching parameter snapshot. Each subsequent step contributes one raw state row. A paused simulation produces no samples. Pausing the plot or changing its decimation leaves acquisition running. A reset preserves the clock rewind in the file, and a change in step size appears directly in the timestamp differences.

The previous matrices are now groups under `/groups/sil_state` and `/groups/sil_param`. Each has a signed 64-bit `time_ns` dataset rounded from simulation seconds. The 27 state and 15 parameter signals retain their names and float32 values under `signals/`. The `/metadata` attributes `sil_state_column_names` and `sil_param_column_names` list the column order. Signal attributes specify units and identity scaling. Both groups use gzip level 3.

The producer stages up to 1,024 rows per batch. HdfUtil queues up to 32 batches and writes on its worker. A full queue rejects a whole batch. The dashboard displays dropped state rows and errors. Stop and GUI shutdown first prevent new captures, then wait for any in-flight capture, submit the pending tail and finalize the file. A session stopped before its first step has two empty groups.

For headless verification with Python, NumPy and h5py, run these commands from the repository root.

```sh
cmake --build ForgeDriveMC/build/host/debug --target SilRecordingTests
python3 ForgeDriveMC/platform/host/test_SilRecording.py ForgeDriveMC/build/host/debug/SilRecordingTests
```

The test uses a temporary directory and compares the recorded channels with direct motor-model output. It exercises a pause, a clock reset, a step-size change, repeated sessions, invalid input and shutdown during acquisition.

### Scheduling and communication

On both targets the communication task initializes USB once after scheduling starts. The shared FdDrv_Delay polls the [driver clock](../fdlib/driver/Drv.md#millisecond-clock). STM32 USB mode selection can therefore defer the lower-priority control task during startup. Keep scheduler interrupts enabled.

The [FreeRTOS configuration](@${fdBase}$@/ForgeDriveMC/FreeRTOSConfig.h) enables the tick hook on both targets. Each hook passes 1 ms through `portTICK_PERIOD_MS` to FdDrv_IncTick. The [Host port](@${fdBase}$@/ForgeDriveMC/platform/HOST/port.cpp) processes scheduler ticks in a signal handler, so tick updates must remain lock-free. Revisit elapsed time accounting if the scheduler rate changes or tickless idle is enabled.

Follow [ownership](#ownership-and-concurrency) when sharing state. On the desktop, check [current receiver integration](../ForgeTool/index.md) before tracing a frame into a plot.

## Ownership and concurrency

Trace [Sys.cpp](@${fdBase}$@/ForgeDriveMC/PmsmControl/Sys.cpp), [Daq.tpp](@${fdBase}$@/fdlib/middleware/Daq/Daq.tpp) and [AbfTx.h](@${fdBase}$@/ForgeDriveMC/PmsmControl/AbfTx.h) together when changing scheduling or buffers.

| Resource | Writer or owner | Handoff |
| --- | --- | --- |
| PWM samples | Sync scan callback | One Push publishes the whole tuple to lcom |
| XMC samples | XMC timer callback | Separate ring with the same single-consumer contract |
| Active batch | lcom through Process | Retain the reservation through incremental calls until every channel is encoded |
| Framed output | Transmit state in lcom | Resume at the unsent offset until the transport accepts all bytes |
| PWM rate transition | Configuration path and lcom | Pause pushes, drain old samples, apply the new rate, then resume |

### Review a shared-state change

- Identify the writer and reader in each execution context. A second diagnostic consumer needs its own handoff. Advancing the same tail would release samples still in use.
- Preserve release publication of head after all writes and acquire observation before reads. Tail publication and observation protect reuse in the other direction. Keep the counter and head snapshot coherent. Never mix manual commits with an active codec reservation.
- Use [AtomicGuard](@${fdBase}$@/fdlib/fd/Atomic.h) for short coupled updates. The [host driver](@${fdBase}$@/fdlib/driver/host/Drv.cpp) uses a recursive mutex. [STM32](@${fdBase}$@/fdlib/driver/stm32/Drv.c) restores the saved interrupt mask on exit. A guard only coordinates participating host threads. Check readers as well as writers when a pair such as d/q must be coherent.
- Keep blocking I/O outside critical sections. ABF mutates payload data during framing. Reframing pending bytes or reusing their storage on a short write corrupts the transfer.

### Failure probes

Stall transmission mid-frame, wrap the ring while a reservation is live, then resume. Verify exact byte order, channel alignment and forward progress. Repeat with a rate change while the ring is full. Check that the old batch drains before the new Sync and that missed samples remain visible as a discontinuity where the counter tracks them.

## Service integration

See [control numerics](../ControlNumerics.md) for conversions and axis signs. Device configuration lives in [FdDrvCfg.py](@${fdBase}$@/ForgeDriveMC/FdDrvCfg.py). For a peripheral change, [regenerate the drivers](CodeGeneration.md) and follow the selected template to the generated instance and its callback.

[Sys.h](@${fdBase}$@/ForgeDriveMC/PmsmControl/Sys.h) owns stream order and channel descriptors. Check the tuple order at each Push when extending discovery. The five PWM fields take ten bytes per slot before state and alignment. See the [DAQ contract](../fdlib/middleware/Daq.md) for ring capacity, compression and loss.

[Fdmc.proto](@${fdBase}$@/ForgeDriveMC/Fdmc/Fdmc.proto) imports services for [registry generation](CodeGeneration.md#rpc-registry-and-test-fixtures). The [StreamSync handler](@${fdBase}$@/ForgeDriveMC/PmsmControl/FdmcRpcDef.cpp) checks the packed byte range, extracts the stream and indexes the codec by that stream. It ignores the channel nibble. Thus 0x02 requests PWM and 0x10 requests XMC. Test an out-of-range stream and a value above 255 as well as valid requests. Distinguish dispatch success from the returned DAQ error.

## Related decisions

- [Driver platform ownership](../fdlib/driver/adr/PlatformOwnership.md)
- [Consumer-owned host MC3P](../fdlib/driver/adr/HostMc3p.md)
- [Typed channel storage](../fdlib/middleware/adr/Storage.md)
- [Independent packing and framing](../fdlib/middleware/adr/Framing.md)
- [Compact, incremental ABF framing](../fdlib/middleware/adr/Abf.md)

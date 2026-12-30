# ForgeDriveMC runtime

Start with [main.cpp](@${fdBase}$@/ForgeDriveMC/main.cpp) for startup and [Sys.cpp](@${fdBase}$@/ForgeDriveMC/PmsmControl/Sys.cpp) for control initialization, callbacks, task creation and rates. Use the [repository map](../Architecture.md) for project boundaries.

```mermaid
flowchart LR
  ADC[Sync scan] --> PWM[PwmLoop]
  PWM --> POS[PosDriver]
  XMC --> POS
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
2. PWM and XMC update [position feedback](PosDriver.md) in every mode. In FOC, XMC derives current references according to the active mode. The position controller uses a divider. The PWM loop transforms measured currents, checks faults, runs current control and produces modulation. Follow early returns when investigating stale telemetry.
3. The sampling callbacks push after each loop returns. PWM records the explicit PWM counter. XMC uses the codec's implicit counter. Use the stream's rate and synchronization data when correlating samples across streams.

## Timing and deployment

The initial configuration uses 20 kHz PWM and 4 kHz XMC. Check the applied configuration for runtime rates. The requested task periods are 1 ms for communication and 5 ms for control. DrainDaq budgets up to 12 processing attempts per pass. A call may return None while waiting for samples. Two consecutive idle results, a pending write or an error end the pass early. PWM targets 64 rows per batch to cover the 40 kHz maximum with five channels and six alternating attempts per pass. XMC targets 32 rows. Both retain the 2 ms partial-batch timeout.

Both targets call FdDrv_Init and FdDrv_CCntInit before application setup. The generated drivers resolve device behavior. The application calls platform_init before Sys::init and platform_run afterward. The [Host launcher](@${fdBase}$@/ForgeDriveMC/platform/host/platform.cpp) keeps the simulation UI on the main thread and runs FreeRTOS on a worker. The [STM32 launcher](@${fdBase}$@/ForgeDriveMC/platform/STM32/platform.c) starts FreeRTOS directly.

### SIL visualization

The [host MC3P provider](@${fdBase}$@/ForgeDriveMC/platform/host/Mc3p.cpp) captures one row after each motor step. [SilScope](@${fdBase}$@/ForgeDriveMC/platform/host/SilScope.cpp) rounds simulation seconds to microseconds and supplies all 27 signals to a shared [rtplot group](../middleware/utils/RtPlot.md). Simulation timestamps advance trigger deadlines. Pausing the simulation stops both timeouts. A separate publisher runs approximately every 16 ms of host time. The main thread draws the [dashboard](@${fdBase}$@/ForgeDriveMC/platform/host/SilGui.cpp) from published frames. Pause holds the waveform while simulation, acquisition and the 1,000-step dashboard summary continue.

The initial view shows phase currents, line-to-neutral voltages and torque. Use Signals to select ground, line-to-line, filtered neutral, EMF, alpha/beta or d/q traces. Auto starts on rising Ia at 2 A with 1 A hysteresis and a 10 ms pre-trigger plus 40 ms post-trigger window. A clock rewind or step-size change clears history and pending captures. The next GUI pass clears the old display and restores the live anchor. Use [Layout](../middleware/utils/RtPlotImGui.md#layout-and-persistence) to organize and save plots.

For the host Debug regression check, build the host application, then run `cmake --build ForgeDriveMC/build/host/debug --target SilScopeTests` and `ForgeDriveMC/build/host/debug/SilScopeTests`. The test steps the real motor model with controlled inputs and uses headless ImGui and ImPlot contexts.

### SIL recording

The SIL dashboard uses the [rtplot recording controls](../middleware/utils/RtPlotImGui.md#optional-hdf5-recording). Host builds discover HDF5 C++ by default. Set `FD_SIL_HDF=OFF` to disable recording. The motor model and scope tests build without HDF5.

The dashboard now records the 27 selectable SIL scope signals. The former motor-state and parameter snapshot files are replaced by `/groups/shared` with one time axis. The values are the float64 rows supplied by SilScope, and `time_ns` is simulation time rounded to microseconds and expressed in nanoseconds. A clock rewind remains visible in the continuous file. Scope reset clears the displayed capture while recording continues.

For headless verification with Python, NumPy and h5py, run these commands from the repository root.

```sh
cmake --build ForgeDriveMC/build/host/debug --target SilRecordingTests
python3 ForgeDriveMC/platform/host/test_SilRecording.py ForgeDriveMC/build/host/debug/SilRecordingTests
```

The test compares raw model values with continuous recordings and a paused window. It also checks held-trigger export after history wraps, independent timebases, a clock reset, repeated sessions, invalid input and shutdown during acquisition.

### Scheduling and communication

On both targets the communication task initializes USB once after scheduling starts. The shared FdDrv_Delay polls the [driver clock](../fdlib/driver/Drv.md#millisecond-clock). STM32 USB mode selection can therefore defer the lower-priority control task during startup. Keep scheduler interrupts enabled.

The [FreeRTOS configuration](@${fdBase}$@/ForgeDriveMC/FreeRTOSConfig.h) enables the tick hook on both targets. Each hook passes 1 ms through `portTICK_PERIOD_MS` to FdDrv_IncTick. The [Host port](@${fdBase}$@/ForgeDriveMC/platform/host/port.cpp) counts pending simulation ticks with a lock-free atomic. The signal handler takes one snapshot and advances FreeRTOS once per elapsed tick before rescheduling. The SIL worker waits for the idle hook after each tick so ready tasks finish before the next simulated millisecond. The idle hook acknowledges completion without waiting. Scheduler shutdown releases the worker. Host delays can slow simulation relative to wall time. Tasks must yield rather than poll for future simulation ticks. Revisit elapsed time accounting if the scheduler rate changes or tickless idle is enabled.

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

A retained crash or failed status read blocks control initialization. A successful NoRecord read permits recovery. Host reports Unavailable because it lacks retention. After recovery, control starts idle with a zero setpoint and the main outputs held off. Clearing the record only permits initialization. An explicit non-idle SetControlMode command must pass the normal feedback checks before an active phase command can enable the outputs.

Startup supplies [FdDev](../fdlib/middleware/FdDev.md) with product `Fdmc`, firmware version `0.1.0`, hardware revision 0 (unspecified), the generated `Fdmc::SchemaFingerprint` and lowercase FDGEN device name. The application keeps this metadata in a static read-only object with a zero UID. The [driver](../fdlib/driver/Drv.md#device-uid) supplies the UID per request. SIL uses `FDMC_SIL_UID` as an unsigned integer, defaulting to 1. Assign different values for distinct virtual instances. STM32 now hashes all three factory words with FNV-1a. Devices previously identified by the XOR fold may report a different UID after upgrading. Update any saved device associations accordingly.

See [control numerics](../ControlNumerics.md) for conversions and axis signs. Device configuration lives in [FdDrvCfg.py](@${fdBase}$@/ForgeDriveMC/FdDrvCfg.py). For a peripheral change, [regenerate the drivers](CodeGeneration.md) and follow the selected template to the generated instance and its callback.

[Sys.h](@${fdBase}$@/ForgeDriveMC/PmsmControl/Sys.h) owns stream order and channel descriptors. Check the tuple order at each Push when extending discovery. The five PWM fields take ten bytes per slot plus four bytes for the tick counter, before state and alignment. See the [DAQ contract](../fdlib/middleware/Daq.md) for ring capacity, compression and loss.

[Fdmc.proto](@${fdBase}$@/ForgeDriveMC/Fdmc/Fdmc.proto) imports services for [registry generation](CodeGeneration.md#rpc-registry-and-test-fixtures). The [StreamSync handler](@${fdBase}$@/ForgeDriveMC/PmsmControl/FdmcRpcDef.cpp) checks the packed byte range, extracts the stream and indexes the codec by that stream. It ignores the channel nibble. Thus 0x02 requests PWM and 0x10 requests XMC. Test an out-of-range stream and a value above 255 as well as valid requests. Distinguish dispatch success from the returned DAQ error.

## Inspect position feedback

Call `Fdmc.Fdmc.GetPositionSensor` with `{}` to inspect the source currently bound to motor 1, its simulation flag, pole pairs, offsets and feedback status. Hall adds the six codes in sector order and timeout. Encoder adds decoded counts per turn, maximum speed, index referencing and velocity window. Both report direction and commutation delay. Model and OpenLoop return the common fields.

Load the matching `Fdmc.desc` in ForgeTool to inspect the rebuilt firmware. An already running process keeps its original schema.

## Related decisions

- [Driver platform ownership](../fdlib/driver/adr/PlatformOwnership.md)
- [Consumer-owned host MC3P](../fdlib/driver/adr/HostMc3p.md)
- [Typed channel storage](../fdlib/middleware/adr/Storage.md)
- [Independent packing and framing](../fdlib/middleware/adr/Framing.md)
- [Compact, incremental ABF framing](../fdlib/middleware/adr/Abf.md)

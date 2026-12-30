# Execution and startup

[main.cpp](@${fdBase}$@/ForgeDriveMC/main.cpp) calls FdDrv_Init, platform_init, FdDev::Init, Sys::init and platform_run in that order. Host initializes the window before control. STM32 enters the scheduler directly. [Sys.cpp](@${fdBase}$@/ForgeDriveMC/PmsmControl/Sys.cpp) requests emergency shutdown, initializes the cycle counter and XMC codec, creates lcom, attempts control initialization and creates ctrl. Both tasks use static storage.

## Startup gate

```mermaid
flowchart TD
  A[InitializeControl] --> B{Crash status}
  B -->|Failed read or record| C[Mark recovery]
  C --> R[Retry in ctrl]
  B -->|NoRecord or Unavailable| D[Apply eight settings]
  D -->|Rejected| R
  D -->|Accepted| F[Init position and MC3P, float, enable XMC]
  F --> G{Normal boot and non OpenLoop}
  G -->|No| H[Idle]
  G -->|Yes| I[Try FOC torque]
  I -->|Rejected| H
  I -->|Accepted| J[Request 5 N m]
  J --> K[Publish readiness]
  H --> K
```

Normal startup can request torque before a client connects. The automatic attempt runs once per successful initialization. If readiness arrives later, send an explicit mode request. OpenLoop starts with zero commanded velocity. Recovery holds main outputs off until an active phase command. A failed crash read also selects recovery. Host reports Unavailable because it lacks retention.

The eight checks cover PWM, analog, Scomm, model and four PIDs. The return from PmsmControl::Init is ignored. ControlReady indicates completion of the application sequence, so check the [position status](PosDriver.md) independently. The ctrl task retries failed initialization at its requested period. See [protection and recovery](Protection.md).

## Execution contexts

| Context | Trigger and nominal cadence | Work and ownership |
| --- | --- | --- |
| PWM | MC3P synchronized scan, initially 20 kHz | Advance position, read analog inputs, check readiness, dispatch mode, increment tick, push PWM tuple |
| XMC | XMC timer period, 4 kHz | Tick position, copy mechanical state, increment tick, update references when eligible, push XMC tuple |
| Sensor events | Hall change and commutation or encoder index | Forward to the selected position instance. Motion and delay determine event times. |
| ctrl | FreeRTOS priority 2, 5 ms | Retry initialization or visit registered tasks in table order. Scomm advances at most one stage per visit. |
| lcom | FreeRTOS priority 3, 1 ms | Initialize transport once, resume pending writes, parse input, dispatch RPC, drain DAQ |
| Tick | 1 kHz | Advance driver time. Host also coordinates idle completion. |
| Background | DMA completion on requested regular scan | OnBgScan is empty. No periodic background conversion request in the control loop. |
| Host display | Main thread and independent publisher | Draw published frames and publish scope snapshots on wall time. |

[Sys.h](@${fdBase}$@/ForgeDriveMC/PmsmControl/Sys.h) reserves 384 StackType_t entries per application task. RPC dispatch uses generated maximum argument and return buffers on the communication stack. The receive payload is static. [FreeRTOSConfig.h](@${fdBase}$@/ForgeDriveMC/FreeRTOSConfig.h) enables preemption and disables time slicing and tickless idle.

## Sampling and timing

```mermaid
sequenceDiagram
  participant T as MC3P timer
  participant A as MC3P ADC
  participant P as PWM callback
  participant X as XMC
  participant D as DAQ
  T->>A: Compare reference rises on TRGO
  A->>A: Bus then W then U
  A->>P: Injected sequence complete
  P->>P: Position tick and ReadSync
  P->>T: Phase state and compare writes
  P->>D: PWM row with tick
  X->>X: Position snapshot and references
  X->>D: XMC row
```

This is one illustrative ordering. The XMC timer runs independently of the MC3P timer. At startup five PWM periods fit one XMC period. A 5 ms control interval spans roughly 100 scans and 20 XMC updates. Position runs every tenth eligible FOC XMC update. PWM can change from 5 to 40 kHz, giving 200 to 25 µs per cycle. Conversion time, interference and output update timing consume part of that budget.

The [STM32 provider](@${fdBase}$@/fdlib/driver/stm32/Mc3p.c) uses center-aligned PWM and a dedicated trigger compare near half reload. The injected interrupt clears the completion flag before dispatch. The timer update handler clears its flag. Live PWM reconfiguration rewrites reload and dead time but does not recompute the trigger compare in that path. Check the actual trigger position and timer frequency after a rate change. The [board configuration](@${fdBase}$@/ForgeDriveMC/FdDrvCfg.py) assigns sync priority 0, timer and position 1, XMC 2, background DMA 5 and USB 6. These are interrupt priorities, separate from task priorities. Host uses [scheduled callbacks](Sil.md).

The scan measures cycle count around PwmLoop and discards elapsed time before publication. It excludes ADC latency and the push. The Host weak counter returns zero. No execution histogram, deadline monitor or worst-case bound follows from these measurements.

## Scheduling and communication

On both targets the communication task initializes USB once after scheduling starts. The shared FdDrv_Delay polls the [driver clock](../fdlib/driver/Drv.md#millisecond-clock). STM32 USB mode selection can therefore defer the lower-priority control task during startup. Keep scheduler interrupts enabled.

The [FreeRTOS configuration](@${fdBase}$@/ForgeDriveMC/FreeRTOSConfig.h) enables the tick hook on both targets. Each hook passes 1 ms through `portTICK_PERIOD_MS` to FdDrv_IncTick. The [Host port](@${fdBase}$@/ForgeDriveMC/platform/host/port.cpp) counts pending simulation ticks with a lock-free atomic. The signal handler takes one snapshot and advances FreeRTOS once per elapsed tick before rescheduling. The SIL worker waits for the idle hook after each tick so ready tasks finish before the next simulated millisecond. The idle hook acknowledges completion without waiting. Scheduler shutdown releases the worker. Host delays can slow simulation relative to wall time. Tasks must yield rather than poll for future simulation ticks. Revisit elapsed time accounting if the scheduler rate changes or tickless idle is enabled.

Follow [ownership](Daq.md#ownership-and-concurrency) when sharing state. On the desktop, check [current receiver integration](../ForgeTool/index.md) before tracing a frame into a plot.

## Shared state

The XMC reference pair is written under a guard. PWM reads its components directly. STM32 interrupt masking protects the writer against interruption during publication. Host readers need compatible synchronization or serialized execution. A guard on one side alone cannot establish a general cross-thread snapshot guarantee.

### Review a shared-state change

- Identify the writer and reader in each execution context. A second diagnostic consumer needs its own handoff. Advancing the same tail would release samples still in use.
- Preserve release publication of head after all writes and acquire observation before reads. Tail publication and observation protect reuse in the other direction. Keep the counter and head snapshot coherent. Never mix manual commits with an active codec reservation.
- Use [AtomicGuard](@${fdBase}$@/fdlib/fd/Atomic.h) for short coupled updates. The [host driver](@${fdBase}$@/fdlib/driver/host/Drv.cpp) uses a recursive mutex. [STM32](@${fdBase}$@/fdlib/driver/stm32/Drv.c) restores the saved interrupt mask on exit. A guard only coordinates participating host threads. Check readers as well as writers when a pair such as d/q must be coherent.
- Keep blocking I/O outside critical sections. ABF mutates payload data during framing. Reframing pending bytes or reusing their storage on a short write corrupts the transfer.


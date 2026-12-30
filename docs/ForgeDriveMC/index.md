# ForgeDriveMC

ForgeDriveMC controls one permanent magnet synchronous motor. The application owns the feedback policy, mode transitions, regulator scheduling and telemetry selection. Generated bindings select peripherals and the position implementation. fdlib supplies reusable control mathematics, drivers and middleware. ForgeTool connects through the same protocol on both targets.

```mermaid
flowchart LR
  B[Board and schema] --> G[Generated bindings]
  G --> S[Sys and PmsmControl]
  S --> P[Position source]
  S --> M[MC3P]
  S --> F[fdlib math]
  P --> H[Target drivers]
  M --> H
  H --> T[STM32 peripherals or Host simulation]
  S --> D[RPC and DAQ]
  D <--> C[ForgeTool]
```

## Engineering reference

| Question | Guide |
| --- | --- |
| What runs at startup and on each interrupt? | [Execution and startup](Execution.md) |
| Which values come from the board or client? | [Configuration](Configuration.md) and [code generation](CodeGeneration.md) |
| How does feedback become a phase command? | [Position feedback](PosDriver.md) and [FOC](Foc.md) |
| What stops the bridge and how does it restart? | [Protection](Protection.md) |
| How are parameters identified? | [Self-commissioning](Scomm.md) |
| How do clients command and observe the motor? | [Control API](Api.md) and [acquisition](Daq.md) |
| How does the virtual plant run? | [SIL](Sil.md) |
| What is unfinished? | [Features and roadmap](Features.md) |

The fast path works with fixed-size state and fixed-point arithmetic. The task layer handles communication and staged identification. The [execution decision](adr/ControlTiming.md) explains the trade-off. For a control change, follow the generated scan callback through mode dispatch and compare the resulting phase command with the published tuple.

## Timing and deployment

The RTOS tick hook advances the driver clock by 1 ms. [Execution and startup](Execution.md) describes the callback order, rate limits and Host synchronization. [Code generation](CodeGeneration.md) describes the per-target build trees.

## Device identity

Startup supplies [FdDev](../fdlib/middleware/FdDev.md) with product `Fdmc`, firmware version `0.1.0`, hardware revision 0 (unspecified), the generated `Fdmc::SchemaFingerprint` and lowercase FDGEN device name. The application keeps this metadata in a static read-only object with a zero UID. The [driver](../fdlib/driver/Drv.md#device-uid) supplies the UID per request. SIL uses `FDMC_SIL_UID` as an unsigned integer, defaulting to 1. Assign different values for distinct virtual instances. STM32 now hashes all three factory words with FNV-1a. Devices previously identified by the XOR fold may report a different UID after upgrading. Update any saved device associations accordingly.

See [control numerics](../ControlNumerics.md) for conversions and axis signs. Device configuration lives in [FdDrvCfg.py](@${fdBase}$@/ForgeDriveMC/FdDrvCfg.py). For a peripheral change, [regenerate the drivers](CodeGeneration.md) and follow the selected template to the generated instance and its callback.

## Related decisions

- [Position feedback binding](adr/PositionFeedback.md)
- [Control timing](adr/ControlTiming.md)
- [Commissioning through the FOC voltage path](adr/Commissioning.md)

- [Driver platform ownership](../fdlib/driver/adr/PlatformOwnership.md)
- [Consumer-owned host MC3P](../fdlib/driver/adr/HostMc3p.md)
- [Typed channel storage](../fdlib/middleware/adr/Storage.md)
- [Independent packing and framing](../fdlib/middleware/adr/Framing.md)
- [Compact, incremental ABF framing](../fdlib/middleware/adr/Abf.md)

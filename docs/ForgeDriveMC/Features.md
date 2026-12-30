# Features and roadmap

| Capability | Status and boundary |
| --- | --- |
| Torque, speed and position | Implemented through [FOC](Foc.md) with mode-specific feedback gates. |
| Hall, encoder, OpenLoop and Model | Build-selected [sources](PosDriver.md). Model requires Host. OpenLoop supplies commanded phase for torque only. |
| Self-commissioning | Partial. [Resistance and inductance](Scomm.md) estimates stay internal. Completion and cancellation need explicit handling. |
| Protection | [Scan checks and emergency paths](Protection.md) implemented with distinct recovery behavior. |
| RPC and acquisition | [Control methods](Api.md) and [two streams](Daq.md) implemented. |
| SIL | [Host application](Sil.md) with averaged inverter, selectable feedback and optional HDF5. |
| Trapezoidal commutation | MC3P supports trap sectors. The application exposes no six-step motor mode. |
| Stop strategies | Coast, Ramp and EmergencyPlug appear in the schema. The mode setter exposes Idle with floating outputs. |

## Development candidates

The [FOC TODO](@${fdBase}$@/ForgeDriveMC/PmsmControl/PmsmControlFoc.cpp) calls for fixed-point maximum torque per ampere with precomputed coefficients. The current branch produces zero references when selected. The [schema](@${fdBase}$@/ForgeDriveMC/Fdmc/Fdmc.proto) declares profile points and identification stages, but the task uses its own program counter. See [proposed profiling](Scomm.md#proposed-profiling-work) for flux linkage, inertia, friction and operating-point estimates.

Execution profiling is a proposed extension. The [scan callback](Execution.md#sampling-and-timing) already brackets PwmLoop with cycle reads. A useful measurement would distinguish scan latency, computation, publication and task interference, report peak and distribution by mode and rate, and establish the counter frequency on each target. Host wall time cannot establish MCU deadline compliance.

The [SIL visualization issue](https://github.com/Omar-Magdy0/ForgeDrive/issues/38) describes waveform and angle views. Consult the [current dashboard](Sil.md#sil-visualization) for implemented signals. The proposed work here has no assigned release or schedule.

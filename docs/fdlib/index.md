# fdlib

fdlib provides reusable embedded building blocks. Choose the component that owns the operation. The caller owns system configuration, scheduling, service composition and application policy.

| Domain | Start here | What to establish before use |
|---|---|---|
| Host utilities | [RtPlot](../middleware/utils/RtPlot.md), [Dear ImGui frontend](../middleware/utils/RtPlotImGui.md), [HDF5 signals](../middleware/utils/HdfUtil.md) | Acquisition clocks, signal history, display controls and recording capacity |
| Core | [C ring](@${fdBase}$@/fdlib/fd/CRing.h), [C++ ring](@${fdBase}$@/fdlib/fd/Ring.h), [atomics](@${fdBase}$@/fdlib/fd/Atomic.h) | Storage lifetime, capacity, reservation ownership, publication order and platform synchronization |
| Mathematics | [Fixed point](@${fdBase}$@/fdlib/math/qmath.h), [trigonometry](@${fdBase}$@/fdlib/math/trig.h), [control](@${fdBase}$@/fdlib/math/control.h) | Units, fractional bits, phase encoding, input range and saturation |
| [Middleware](middleware/index.md) | [ABF](middleware/Abf.md), [FDRPC](middleware/Rpc.md), [DAQ](middleware/Daq.md) | Frame boundaries, buffer lifetime, schema compatibility and recovery after loss |
| [Drivers](driver/index.md) | [Timer](driver/Timer.md), [MC3P](driver/Mc3p.md) | Generated instance names, resource ownership, callback context and backend capabilities |

## Integration boundaries

- Start with the public declaration and module contract. Dependencies vary by component. For example, the DAQ encoder uses ETL and atomic publication while the decoder accepts caller-owned storage and generated descriptors.
- Keep protocol data independent of the transport. An application selects which services to expose, routes frames and decides how to handle backpressure.
- For hardware access, select a [driver backend](driver/index.md#platforms) and inspect the emitted interface. Separate portable behavior from vendor resource mappings and simulation assumptions.

For verification, check the [host test targets](@${fdBase}$@/fdlib/CMakeLists.txt) for actual coverage. A passing host case only exercises the included implementation. Verify timing, resource assignment and peripheral behavior on the selected platform.

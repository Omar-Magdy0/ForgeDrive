# 006 — Support runtime and compile-time driver polymorphism

**Status** Accepted

**Scope** Generated fdlib instance APIs in C and C++.

## Context and constraints

Some callers only know the selected instance at runtime. Others always use the same peripheral, often inside a time-sensitive loop. Both need concise calls without duplicating driver state or requiring application code to repeat handle and function names.

## Decision and rationale

Generate both dispatch paths from one method description. Resource bindings remain fixed under [decision 001](001-Generation.md). Runtime selection chooses among the instances already generated.

| Caller knows | Example with a configured timer named Pulse | Reason |
|---|---|---|
| Only the runtime ID | `FdTimer_Enable(id, true)` | An enum dispatcher selects the implementation and handle. C and C++ callers can choose an instance dynamically. |
| The instance at compile time in C | `FdTimerInst_Enable(Pulse, true)` | Token expansion selects a direct call and supplies the handle. |
| The instance at compile time in C++ | `Fd::Pulse::Enable(true)` | The alias names a template specialization. Generic code can accept the driver as a type and call `Timer::Enable(true)`. |

C++ template metaprogramming provides static polymorphism without a per-object virtual dispatch table. Short aliases keep specialized types out of routine calls. The three forms use the same instance state. Shared methods reuse one handle-based implementation. Instance-independent methods omit the selector entirely.

Events bind by generated symbol name. The instance and event are known at build time, so the driver can invoke the consumer's function directly without maintaining a runtime callback registry.

## Trade-offs and reconsideration

Runtime dispatch can add a branch. Specializations can duplicate code. The design aims to maximize inlining and per-instance optimization while minimizing runtime overhead and indirection. Verify the result on the selected compiler and target. Generated IDs follow configuration order and can change across builds. Revisit the selection model if instances must be created dynamically or IDs must remain stable externally.

## Evidence and related decisions

See [api.j2](../../fdlib/driver/gen/api.j2), [method kinds](../fdlib/driver/Driver.md#method-kinds), [event binding](../fdlib/driver/Driver.md#binding-events) and the [Timer declarations](@${fdBase}$@/fdlib/driver/Timer.h).

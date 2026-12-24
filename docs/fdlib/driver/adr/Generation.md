# Bind driver resources at build time

**Status** Accepted

**Scope** fdlib driver generation, peripheral ownership and platform integration.

## Context and constraints

A single behavioral operation can depend on a timer, GPIO, ADC, DMA, clocks and interrupt handlers. Their setup order and bindings depend on the device. Requiring each application to coordinate these resources would couple application logic to peripheral details and scatter responsibility for the same operation across several callers.

## Decision and rationale

Generate **statically bound, monolithic drivers** for the configured instances. Monolithic refers to ownership of a complete behavior within one driver. Each driver can coordinate several peripherals while exposing a small application-facing API. It can still share implementation helpers and platform services.

| Owner | Responsibility |
|---|---|
| Consumer | Select instances and resources, set operating parameters, implement declared events and own application policy. |
| Generator and platform backend | Resolve device capabilities and resource assignments, diagnose conflicts, and emit the required clock, DMA, interrupt and callback bindings. |
| Driver instance | Own the configured operation, its state and the sequence of peripheral interactions behind the API. |

For example, a synchronized bridge scan involves a timer trigger, converter ranks and an interrupt. A background scan also needs DMA storage and a completion path. The consumer requests the operation and handles its completion without recreating those linkages for each board.

Resolve as much of this wiring as possible before execution. Concrete instance symbols and known resource mappings give the compiler opportunities to inline calls, specialize each instance and eliminate repeated lookups and pointer indirection. Runtime settings such as frequency and duty remain adjustable. Static binding does not establish a worst-case execution time or guarantee inlining.

Interface generation and implementation selection have separate inputs. The consumer can [exclude a platform implementation](../index.md#implementation-selection) while retaining shared behavior and static dispatch. Selection precedes resource collection and rendering because removing a source at link time would leave its resource claims and interrupt bindings in the generated system.

Common FDGEN owns the syntax, source locations and deterministic dispatch of [post-render directives](../index.md#post-render-directives). The backend owns the meaning of each directive and any code it emits before or after the scan. This keeps the parser independent of device resources and allows backends to omit directives entirely.

## Trade-offs and reconsideration

Generation moves complexity into templates, resource validation and build diagnostics. Per-instance specialization can increase code size. Check emitted code and target measurements when size or latency matters. Revisit individual bindings if a resource must be reassigned at runtime or shared across drivers. Make ownership and arbitration explicit in that case.

The current generator replaces its destination. Shared output directories can cause stale or conflicting builds. Output isolation is a build concern independent of static driver ownership.

## Evidence and related decisions

[Resource processing](@${fdBase}$@/fdlib/driver/Gen/Drv.py) checks named DMA conflicts. The [STM32 generator](@${fdBase}$@/fdlib/driver/stm32/Gen/Gen.py) handles clock and interrupt requests. These checks do not prove that every mapping is correct. See the [driver pipeline](../index.md#driver-specialization), [generation procedures](../../../CodeGeneration.md), [API dispatch](DriverDispatch.md) and [consumer-owned host simulation](HostMc3p.md).

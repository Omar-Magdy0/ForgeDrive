# Resolve platform differences behind the driver API

**Status** Accepted

**Scope** fdlib drivers, FDGEN, generated builds and consumers of driver APIs, including verification procedures.

## Context and constraints

A missing time source surfaced during USB initialization. Remapping HAL calls for selected USB sources made those files use driver time while other peripherals still read the vendor counter. Separate delay implementations also let a simulation advance its own clock during a wait. That hid a missing tick producer that would stall the same operation on hardware.

A fix must cover every caller of the affected operation. A verification procedure must exercise the public path that applications rely on.

## Alternatives considered

- Branching on the platform in each caller makes individual fixes easy but duplicates initialization order, timing and failure handling.
- Per-source compiler aliases change the meaning of a vendor call according to which file contains it. New drivers can silently bypass the fix.
- Moving application scheduling and simulation policy into fdlib would couple independent consumers to one runtime.

## Decision and rationale

**For the same operation, shared consumer code follows one path on Host and embedded targets.** Resolve hardware differences in `fdlib/driver` and its generation infrastructure. Consumer-local workarounds for missing shared capabilities are prohibited.

| Owner | What belongs here |
|---|---|
| Shared driver API and implementation | Portable operations, units, lifecycle and common logic. Keep one implementation when behavior is identical. |
| Platform backend | Device headers, peripheral setup, vendor hooks, interrupt mechanics and simulation primitives. Bind vendor functions through their supported integration points. |
| FDGEN and generated build | Resolve the configured device, instances, resources, sources, include paths and dependencies. Edit generator inputs and regenerate. |
| Consumer | Select configuration and operating parameters, order initialization, supply declared callbacks, choose scheduling policy and handle errors. Keep GUI launchers, RTOS ports and application-specific simulation models outside shared control logic. |
| Verification procedure | Use the same public initialization, transport, commands, observations and acceptance rules across targets. Bind a mock or stub behind the declared interface when the procedure calls for one. State what the mock can verify. |

For example, the [shared delay](../Drv.md#millisecond-clock) observes driver milliseconds. The application starts one producer before timed operations. The [STM32 system layer](../STM32/STM32.md#drv) supplies the vendor timing functions for all peripherals. A caller can initialize USB without knowing which timer, interrupt or simulation worker advances time.

### Missing infrastructure

Apply the [mandatory infrastructure rule](../../../EngineeringRules.md#missing-reusable-infrastructure). For example, check whether startup connected the existing tick producer before declaring a gap. If a producer is missing, a weak initialization callback can report failure before USB starts when the interface supports it. An empty delay callback would skip a required wait, and a clock that always returns zero could hang initialization.

## Consequences and reconsideration

A backend may lack a capability. Report that limitation at configuration time or through the documented API. Keep the verification result explicit. Never substitute a passing stub, skip a check silently or weaken an acceptance range to hide a backend defect.

A genuine difference in application policy belongs in a launcher, configuration or declared provider. If a new operation requires different public semantics, document the capability, affected callers and evidence in the owning specification and revisit this decision before introducing a platform split in shared code.

### Review checklist

1. Trace the failing caller through the public declaration, generated instance, backend and tests. Identify who supplies each prerequisite, including clocks and callbacks.
2. Inspect the diff for new platform conditionals, vendor includes, duplicate startup or wait paths, source-specific aliases and build switches. For each, check whether the backend or generator already owns the choice. Remove obsolete workarounds when fixing the cause.
3. For a missing provider, check the [infrastructure rule](../../../EngineeringRules.md#missing-reusable-infrastructure). If a weak callback is used, verify the failure path and check which definition the linker selects when a provider is available.
4. Regenerate affected configurations in separate build trees. Check the emitted bindings and link the affected targets. For a shared vendor hook, check a second caller or a configuration without the original peripheral.
5. Exercise the shared behavior and relevant failure paths. Report build, simulation and hardware evidence separately, including any unverified targets.

## Evidence and related records

See [resource binding](Generation.md), [tick ownership](Tick.md), [consumer-provided simulation](HostMc3p.md), the [STM32 HAL bindings](@${fdBase}$@/fdlib/driver/stm32/System.c) and [tick and delay tests](@${fdBase}$@/fdlib/test/driver/test_tick.cpp).

# Select driver implementations in the platform build

**Status** Accepted

**Scope** Dvp platform modules, native drivers and verification-specific Host behavior.

## Context and constraints

Dvp exercises the same public calls and acceptance criteria on Host and STM32. The generated STM32 MC3P implementation owns its handle. On Host the consumer supplies that handle and any behavior the procedure needs beyond the generated methods.

## Alternatives considered

Defining the handle in the shared procedure would compete with the native definition. Excluding MC3P everywhere would remove the STM32 implementation and its resource bindings. A weak fallback could let a procedure link without the behavior it intends to check.

## Decision and rationale

Link the generated `fd_drv` target and load the selected platform's `platform.cmake`. STM32 adds application runtime sources and binary conversion while retaining the generated native driver. Host adds its local MC3P source only for the Mc3p procedure. The current scaling check needs coefficient storage, so the Host provider supplies `Dut` and the generated methods perform the round trip.

## Consequences and reconsideration

A passing Host scaling check provides no evidence about PWM, ADC sequencing or DMA. Even on STM32 this procedure leaves those operations unstarted. If a later test needs scan events or bridge dynamics, establish the required Host behavior and evidence before claiming coverage. Keep unsupported operations visible.

## Evidence and related records

See [procedure coverage](../index.md#what-each-procedure-verifies), [Host CMake](@${fdBase}$@/Dvp/platform/host/platform.cmake), [Host storage](@${fdBase}$@/Dvp/platform/host/Mc3p.cpp), [STM32 CMake](@${fdBase}$@/Dvp/platform/stm32/platform.cmake), [platform ownership](../../fdlib/driver/adr/PlatformOwnership.md) and [Host MC3P ownership](../../fdlib/driver/adr/HostMc3p.md).

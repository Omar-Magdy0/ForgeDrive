# Select driver implementations in the platform build

**Status** Accepted

**Scope** Dvp platform modules, native drivers and verification-specific Host behavior.

## Context and constraints

Dvp exercises the same public calls and acceptance criteria on Host and STM32. The generated STM32 MC3P implementation owns its handle. On Host the consumer supplies that handle and any behavior the procedure needs beyond the generated methods.

## Alternatives considered

Defining the handle in the shared procedure would compete with the native definition. Excluding MC3P everywhere would remove the STM32 implementation and its resource bindings. A weak fallback could let a procedure link without the behavior it intends to check.

## Decision and rationale

Link the generated `fd_drv` target and load the selected platform's `platform.cmake`. STM32 adds application runtime sources and binary conversion while retaining the generated native driver. Host adds its local MC3P source only for the Mc3p procedure. The Host provider supplies `Dut`, simulated phase outputs and configurable ADC samples. The generated methods perform the shared scaling and modulation calculations.

## Consequences and reconsideration

The Mc3p procedure defines weak defaults for command handling, mock cleanup and output reporting. The default rejects unsupported commands and leaves physical observations for the bench. The Host provider overrides these functions with strong definitions in its own translation unit.

A passing Host scaling check provides no evidence about PWM, ADC sequencing or DMA. Host scan events exercise the procedure and the simulated channel routing. Physical timing, ADC sequencing and DMA require target evidence.

## Evidence and related records

See [procedure coverage](../index.md#what-each-procedure-verifies), [Host CMake](@${fdBase}$@/Dvp/platform/host/platform.cmake), [Host provider](@${fdBase}$@/Dvp/platform/host/Mc3p.cpp), [STM32 CMake](@${fdBase}$@/Dvp/platform/stm32/platform.cmake), [platform ownership](../../fdlib/driver/adr/PlatformOwnership.md) and [Host MC3P ownership](../../fdlib/driver/adr/HostMc3p.md).

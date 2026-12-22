# Drv platform services

[Drv.h](@${fdBase}$@/fdlib/driver/Drv.h) exposes startup, critical sections, delays and a cycle counter through a C interface. It also emits device identity macros. Unlike [instance drivers](Driver.md#instances-and-ownership), Drv exposes one global `FdDrv DRV`. See [Host](Host/Host.md#drv) and [STM32](STM32/STM32.md#drv) for the actual startup and timing behavior.

## Types and macros

[Drv.h](@${fdBase}$@/fdlib/driver/Drv.h) defines `FdDrv` for platform state, `FdDrvAtomicState` for an entry token and `CCnt` for a 32-bit count. `FDDRV_CCNT_AVAILABLE` is a compile-time capability flag. The constants `FDDRV_ERR_INVALID_ARG` and `FDDRV_ERR_RANGE` do not imply that every driver checks arguments. The `__FDGEN__CLK_EN`, `__FDGEN__IRQ_EN` and `__FDGEN__IRQ_BIND` markers are [generation directives](STM32/STM32.md).

## Methods

Use the same C functions from C or C++. Drv has no generated instance enum, token dispatch or C++ specialization.


| Operation | Declaration | Contract |
|---|---|---|
| Initialize | [FdDrv_Init](@${fdBase}$@/fdlib/driver/Drv.h) | Pass `&DRV` during startup before dependent drivers and callbacks. The backend performs platform-wide work. Repeated initialization has no portable reset contract. |
| Identify the target | [Generated macros](@${fdBase}$@/fdlib/driver/Drv.h) | `FDDRV_DEVICE_*`, `FDDRV_PLATFORM_*`, `FDDRV_FAMILY_*` and `FDDRV_DEVICE_CPUCORE_*` identify the build. Check the emitted spelling. |
| Enter and leave | [FdDrv_AtomicStart, FdDrv_AtomicEnd](@${fdBase}$@/fdlib/driver/Drv.h) | Save the opaque `FdDrvAtomicState` for each entry. Pass it back exactly once in reverse nesting order on the same execution path. |
| Wait | [FdDrv_Delay](@${fdBase}$@/fdlib/driver/Drv.h) | Blocking delay in milliseconds. Use a context where the time source can advance. No deadline or precise wake-up guarantee. |
| Measure | [FdDrv_CCntInit, FdDrv_CCnt, FdDrv_CCntFreq](@${fdBase}$@/fdlib/driver/Drv.h) | Initialize before measuring. Read a 32-bit count and frequency in Hz. Check [availability](#cycle-measurements) first. |

The handle exposes `adc2Vlt` in volts per count and `adcRefVlt` in volts. Backends initialize these differently. Verify the selected backend before using either field as a reference. An additional handle does not create an independent platform.

## Events

Drv declares no consumer events. [Instance event binding](Driver.md#binding-events) applies to drivers that declare callback symbols.

## Critical sections

Use [Atomic.h](@${fdBase}$@/fdlib/fd/Atomic.h) for `Fd::AtomicGuard` in C++ or the paired `FdAtomicGuard_Begin` and `FdAtomicGuard_End` helpers in C. Keep protected operations short. Every conflicting access must participate in the chosen synchronization scheme. Do not hold a guard across blocking I/O or delays.

```cpp
#include "Atomic.h"

void SetPair(int& first, int& second, int a, int b) {
    Fd::AtomicGuard guard;
    first = a;
    second = b;
}
```

A reader needing a coherent pair must protect the entire read as well. This example assumes the backend covers both execution contexts.

## Cycle measurements

Check `FDDRV_CCNT_AVAILABLE` and a nonzero frequency. A zero reading by itself can also mean reset or wrap. With a stable clock and fewer than 2³² elapsed cycles, unsigned subtraction handles a counter crossing zero. Convert using a wide intermediate, for example `uint64_t(elapsed) * 1000000 / frequency` for whole microseconds. Include read overhead when interpreting short intervals.

## Verification

Exercise nested entry, restoration of the original state and conflicting accesses. Compare timing against an independent reference. The [atomic cases](@${fdBase}$@/test/fd/test_atomic.cpp) exercise primitives. They cannot demonstrate board-level interrupt masking or counter operation.

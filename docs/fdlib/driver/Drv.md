# Drv platform services

[Drv.h](@${fdBase}$@/fdlib/driver/Drv.h) exposes startup, critical sections, delays and a cycle counter through a C interface. It also emits device identity macros. Unlike [instance drivers](index.md#instances-and-ownership), Drv exposes one global `FdDrv DRV`. See [Host](Host/Host.md#drv) and [STM32](STM32/STM32.md#drv) for the actual startup and timing behavior.

## Types and macros

[Drv.h](@${fdBase}$@/fdlib/driver/Drv.h) defines `FdDrv` for platform state and `CCnt` for a 32-bit count. It includes [DrvAtomic.h](@${fdBase}$@/fdlib/driver/DrvAtomic.h) for the critical-section token `FdDrvAtomicState` and entry and exit functions. `FDDRV_CCNT_AVAILABLE` is a compile-time capability flag. The constants `FDDRV_ERR_INVALID_ARG` and `FDDRV_ERR_RANGE` do not imply that every driver checks arguments. The `__FDGEN__CLK_EN`, `__FDGEN__IRQ_EN` and `__FDGEN__IRQ_BIND` markers are [generation directives](STM32/STM32.md).

## Methods

Use the same C functions from C or C++. Drv has no generated instance enum, token dispatch or C++ specialization.


| Operation | Declaration | Contract |
|---|---|---|
| Inspect a crash | `FdDrv_GetCrashField` | A successful read supplies a tagged U32, U64 or Bool value, including zero. A failed read supplies no value. CommonStatus returns NoRecord, Valid or Unavailable. Unavailable identifies unsupported retention. |
| Initialize | [FdDrv_Init](@${fdBase}$@/fdlib/driver/Drv.h) | Pass `&DRV` during startup before dependent drivers and callbacks. The backend performs platform-wide work. Repeated initialization has no portable reset contract. |
| Identify the target | [Generated macros](@${fdBase}$@/fdlib/driver/Drv.h) | `FDDRV_DEVICE_*`, `FDDRV_PLATFORM_*`, `FDDRV_FAMILY_*` and `FDDRV_DEVICE_CPUCORE_*` identify the build. Check the emitted spelling. |
| Enter and leave | [FdDrv_AtomicStart, FdDrv_AtomicEnd](@${fdBase}$@/fdlib/driver/DrvAtomic.h) | Save the opaque `FdDrvAtomicState` for each entry. Pass it back exactly once in reverse nesting order on the same execution path. |
| Schedule ticks | [FdDrv_SysTickInit, FdDrv_SysTickDeinit, FdDrv_OnSysTick](#systick) | Start or stop one whole-millisecond event source with a statically bound handler. |
| Manage time | [FdDrv_TickInit, FdDrv_TickDeinit](@${fdBase}$@/fdlib/driver/Drv.h) | Reset to zero and enable counting, or freeze the last count. |
| Advance and read | [FdDrv_IncTick, FdDrv_TickMs](@${fdBase}$@/fdlib/driver/Drv.h) | IncTick adds the supplied elapsed milliseconds while enabled. Zero leaves the count unchanged. TickMs reads the unsigned 32-bit count. |
| Wait | [FdDrv_Delay](@${fdBase}$@/fdlib/driver/Drv.h) | Busy-wait for elapsed driver milliseconds. Zero returns immediately. The tick producer must run independently. |
| Measure | [FdDrv_CCntInit, FdDrv_CCnt, FdDrv_CCntFreq](@${fdBase}$@/fdlib/driver/Drv.h) | Initialize before measuring. Read a 32-bit count and frequency in Hz. Check [availability](#cycle-measurements) first. |
| Apply fatal safety policy | [FdDrv_OnFatalFault](@${fdBase}$@/fdlib/driver/Drv.h) | Weak application hook invoked from processor fatal fault entry. Implementations must not use scheduling, blocking, allocation, communication or mutable application state unless it is already established as emergency-safe. |

The handle exposes `adc2Vlt` in volts per count and `adcRefVlt` in volts. Both backends use the [ADC conversion contract](Adc.md). An additional handle does not create an independent platform.

## Device UID

[FdDrv_GetUid](@${fdBase}$@/fdlib/driver/Drv.h) returns a 64-bit instance identifier without requiring initialization. Each call reads the current source. Unsupported hardware returns zero.

STM32 reads the three 32-bit factory words in ascending address order and processes each least-significant byte first. FNV-1a starts at `0xcbf29ce484222325` and XORs each byte before multiplying by `0x100000001b3` modulo 2⁶⁴. Bytes `00 01 02 03 04 05 06 07 08 09 0a 0b` yield `0x2d7d4819416d7fb9`. The 96-to-64-bit reduction can collide.

Host reads the environment variable named by the build definition `FDDRV_UID_ENV`, defaulting to `FDDRV_UID`. Use an unsigned integer in decimal or hexadecimal with a `0x` prefix. An absent variable selects virtual UID 1. Configure it before starting concurrent callers.

## Millisecond clock

Initialize the counter before starting its producer. Host and STM32 both call `FdDrv_TickInit()` during `FdDrv_Init()`. Use a single producer to call `FdDrv_IncTick(uint32_t elapsed_ms)`. Pass the whole milliseconds elapsed since the previous update. For example, a 1 kHz interrupt passes `1` and a 100 Hz interrupt passes `10`. A delayed task should report actual elapsed time, including missed intervals. Keep fractional milliseconds in the producer until they accumulate to a whole millisecond.

Batched updates preserve elapsed time but reduce timing resolution. A deadline can be crossed in one update. An increment before initialization or after deinitialization has no effect. Start the producer after initialization and stop it before deinitialization. The counter and enable flag use the [core C atomic API](@${fdBase}$@/fdlib/fd/Atomic.h) in both C and C++. Use the tick functions to access these fields. Core atomics fall back to driver critical sections when native operations are unavailable. A signal handler requires both `FD_ATOMIC_IS_LOCK_FREE(FdAtomicU32)` and `FD_ATOMIC_IS_LOCK_FREE(FdAtomicBool)` to be true. See the [ownership decision](adr/Tick.md).

FdDrv_Delay polls FdDrv_TickMs on every target. It accumulates unsigned differences between successive reads, including across wrap and when the last update overshoots the requested interval. It consumes CPU and can block lower-priority work. Never wait in the producer, with its interrupt masked or while holding a lock it needs.

Zero returns immediately. For a positive request below `FDDRV_MAX_DELAY`, the driver adds one millisecond to account for the first tick arriving partway through a millisecond. With a regular 1 kHz producer, a 10 ms request waits for 11 increments. Batched or irregular updates cannot guarantee the same minimum physical duration. `FDDRV_MAX_DELAY` equals `UINT32_MAX` milliseconds and is the longest finite wait. It receives no extra millisecond.

Read elapsed time with `uint32_t elapsed = FdDrv_TickMs() - start;` over intervals shorter than 2³² ms. Avoid resets during measurement. Finish dependent waits and stop the producer before calling `FdDrv_TickDeinit()`. A stalled producer can leave a blocking delay or timeout pending indefinitely.

## SysTick

Add `"Systick": {}` to the FDGEN configuration when the application owns SysTick. This selects [SilTick scheduling](Host/Host.md#drv) on Host or the [core timer and interrupt vector](STM32/STM32.md#drv) on STM32. Omit the entry when an RTOS owns the vector. Its own hook can advance the counter directly, as in [ForgeDriveMC](../../ForgeDriveMC/index.md#timing-and-deployment).

Define the event once in the application. The driver calls the C symbol directly. A missing handler fails at link time. The handler receives the configured period in milliseconds and decides whether to advance driver time. Keep it short and nonblocking.

```cpp
#include "Drv.h"

void FdDrv_OnSysTick(uint32_t elapsed_ms) {
  FdDrv_IncTick(elapsed_ms);
}
```

Call `FdDrv_SysTickInit(period_ms)` after driver initialization. It starts delivery and returns true on success. A zero period, duplicate start or unsupported hardware interval returns false. The first callback is due one period later. The argument represents one scheduled interval. Interrupts lost during masking cannot be reconstructed from it.

Call `FdDrv_SysTickDeinit()` from foreground code before teardown or changing the period. Repeated stops are harmless. Starting and stopping delivery preserve the millisecond counter.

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

Check `FDDRV_CCNT_AVAILABLE` and a nonzero frequency. The default unavailable path leaves initialization empty and returns zero for both count and frequency. A zero reading by itself can also mean reset or wrap. With a stable clock and fewer than 2³² elapsed cycles, unsigned subtraction handles a counter crossing zero. Convert using a wide intermediate, for example `uint64_t(elapsed) * 1000000 / frequency` for whole microseconds. Include read overhead when interpreting short intervals.

## Verification

The [tick tests](@${fdBase}$@/fdlib/test/driver/test_tick.cpp) cover initialization, batched and zero increments, freeze, restart, wrap, zero, maximum and batched delays, concurrent reads and SysTick event delivery and cancellation across a restart. Exercise nested entry, restoration of the original state and conflicting accesses. Compare timing against an independent reference. The [atomic cases](@${fdBase}$@/fdlib/test/fd/test_atomic.cpp) exercise primitives and shared C and C++ tick access with native operations and forced fallback. They cannot demonstrate board-level interrupt masking or counter operation.

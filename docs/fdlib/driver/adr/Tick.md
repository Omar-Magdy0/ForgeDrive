# Applications own the millisecond tick source

**Status** Accepted

**Scope** Drv timing, standalone procedures and RTOS integration.

## Context and constraints

Driver delays and protocol deadlines need elapsed milliseconds. FreeRTOS already owns the SysTick vector on STM32. Host timers and driver deadlines need a common simulation clock.

## Alternatives considered

An unconditional SysTick handler conflicts with scheduler ownership. Using ST’s default counter would require a separate time base. Remapping calls in selected USB source files left other HAL modules on a different clock. A Host clock read on every query would prevent deterministic manual stepping.

## Decision and rationale

Keep the counter, lifecycle, increment and read operations in [Drv.h](@${fdBase}$@/fdlib/driver/Drv.h). Each application selects one producer and passes elapsed whole milliseconds to the increment function. This keeps the time unit consistent across different callback rates. Applications choose the producer. The optional [SysTick API](../Drv.md#systick) binds a single consumer event at build time. Standalone Dvp uses this interface on both platforms. The driver owns SilTick scheduling and the STM32 interrupt implementation. ForgeDriveMC uses the FreeRTOS tick hook on both targets.

Define FdDrv_Delay inline alongside the counter. Keep the partial first millisecond allowance and saturation at `FDDRV_MAX_DELAY` in the shared delay so vendor adapters can forward the requested duration unchanged. The producer runs independently throughout the wait. Use the [core C atomic operations](@${fdBase}$@/fdlib/fd/Atomic.h) for the counter and enable flag across C and C++. Both headers share the [critical-section declarations](@${fdBase}$@/fdlib/driver/DrvAtomic.h) to avoid a circular include. Only a context that permits driver critical sections can use the guarded fallback. The Host scheduler port checks at compile time that its signal handler can update both fields without locking.

[STM32 System.c](../STM32/STM32.md#drv) provides the strong HAL_GetTick and HAL_Delay definitions. The vendor’s weak symbols let all peripherals share driver time through normal linking. Tick production remains with the application.

## Consequences and reconsideration

Consumers must start the source before timed operations, including USB initialization. Polling consumes CPU and may defer lower-priority tasks. Missed increments extend deadlines. A system that suspends its clock or skips scheduler ticks must account for that elapsed time. Confirm interrupt delivery and USB startup on the board.

## Evidence and related records

See the [API](../Drv.md#millisecond-clock), [Host tests](@${fdBase}$@/test/driver/test_tick.cpp), [Dvp lifecycle](../../../Dvp/adr/Lifecycle.md) and [ForgeDriveMC runtime](../../../ForgeDriveMC/index.md#timing-and-deployment).

# Applications own the millisecond tick source

**Status** Accepted

**Scope** Drv timing, standalone procedures and RTOS integration.

## Context and constraints

Driver delays and protocol deadlines need elapsed milliseconds. FreeRTOS already owns the SysTick vector on STM32. Host timers and driver deadlines need a common simulation clock.

## Alternatives considered

An unconditional SysTick handler conflicts with scheduler ownership. Reading HAL time would require an active HAL time base. A Host clock read on every query would prevent deterministic manual stepping.

## Decision and rationale

Keep the counter, lifecycle, increment and read operations in [Drv.h](@${fdBase}$@/fdlib/driver/Drv.h). Each application selects one producer and calls the increment function itself. Provide an optional periodic callback for standalone consumers. The Host backend schedules events on [SilTick](../Host/Host.md#drv). The STM32 backend owns optional interrupt configuration.

## Consequences and reconsideration

Consumers must start the source before timed operations, including USB initialization. Missed increments extend deadlines. A system that suspends its clock or skips scheduler ticks must account for that elapsed time. Confirm interrupt delivery and USB startup on the board.

## Evidence and related records

See the [API](../Drv.md#millisecond-clock), [Host tests](@${fdBase}$@/test/driver/test_tick.cpp), [Dvp lifecycle](../../../Dvp/adr/Lifecycle.md) and [ForgeDriveMC runtime](../../../ForgeDriveMC/index.md#timing-and-deployment).

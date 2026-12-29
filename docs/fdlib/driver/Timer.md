# Timer

Timer schedules periodic callbacks for a named instance. The portable API controls frequency and counting. A declared channel callback alone does not establish PWM, capture or pulse support. See [Host scheduling](Host/Host.md#timer) and [STM32 interrupts](STM32/STM32.md#timer).

## Types and macros

Each `Timer.instances` entry supplies a unique `name`. The examples assume `Pulse`. [Generation](index.md#instances-and-ownership) creates a handle, instance ID and C++ alias. The current `FdTimerHandle` has no public configuration fields. Configure the instance through its operations.

`FdTimerInst` identifies a runtime instance. `FdTimerInst_Count` and `Fd::TimerBase::Count()` give the configured count. Use `FdTimerInst_Handle(Pulse)`, `FdTimer_Handle(FdTimerInst_Pulse)` or `Fd::Pulse::Handle()` for the same handle.

## Methods

All methods are [instance methods](index.md#method-kinds). For example, choose `FdTimer_Pulse_Enable(&Pulse, true)`, `FdTimerInst_Enable(Pulse, true)`, `FdTimer_Enable(FdTimerInst_Pulse, true)` or `Fd::Pulse::Enable(true)`. The alias is `Fd::Timer<FdTimerInst_Pulse>`.

| Operation | [Timer.h](@${fdBase}$@/fdlib/driver/Timer.h) entry point | Behavior |
|---|---|---|
| Initialize | `Fd::Pulse::Init(freq)` | Supply a positive, achievable integer rate in Hz before enabling. |
| Change rate | `Frequency(freq)` | Requests a new rate. The first affected interval depends on the backend. |
| Request a period | `PeriodNs(ns)` | Converts 1 through 1000000000 ns to integer Hz using `1000000000 / ns` and returns the Frequency result. |
| Start or stop | `Enable(bool)` | Enable after initialization. [Host](Host/Host.md#timer) suppresses pending callbacks on stop. Other backends can still deliver a pending interrupt. |

Init, Frequency and PeriodNs return `FdTimer_Ok` (0) on acceptance, `FdTimer_InvalidArgument` (1) for zero Hz or ns and `FdTimer_OutOfRange` (2) for periods above one second or unsupported rates. Rejection preserves the previous configuration and running state. Enable returns zero. Generated runtime dispatch returns zero for an unknown ID. Check the instance separately. Acceptance indicates that the requested rate fits the backend. Actual cadence depends on integer rounding and callback execution.

## Events

See the [binding example](index.md#binding-events) for both definitions. The callback names come from [Timer.h](@${fdBase}$@/fdlib/driver/Timer.h).

| Event | Definition signature | Contract |
|---|---|---|
| Handle a period | `void FdTimerInst_Event(Pulse, OnPeriod)(void)` | Integrator-supplied C-linkage callback. Keep work bounded and defer blocking operations. |
| Handle a channel | `void FdTimerInst_Event(Pulse, OnChannel)(unsigned int channelNum)` | Supply when referenced by the backend. Check channel capabilities and numbering before use. |

## Usage

Provide callback definitions at link time. Initialize [Drv](Drv.md) and any state accessed by callbacks first.

```cpp
#include "Timer.h"

void StartPulse() {
    if (Fd::Pulse::Init(1000) != FdTimer_Ok) return;
    Fd::Pulse::Enable(true);
}
```

A 250000 ns request gives 4000 Hz before backend quantization. Host accepts 1 through 1000000000 Hz. STM32 divides the timer input clock by the requested Hz and rounds down to whole ticks. With prescaler zero, the interval must fit 2 through 65536 ticks on a 16-bit timer or 2 through 4294967296 ticks on a 32-bit timer. A zero reload blocks counting. At 84 MHz, 1 Hz fits TIM2 but exceeds TIM10 capacity. Both reject rates above 42 MHz.

On Host, the driver serializes timer state changes with callback execution. On STM32, coordinate initialization and rate changes with interrupt execution. Keep callback-owned data alive until the scheduler or interrupt source is quiescent. Neither repeated enables nor phase continuity across changes have a portable guarantee.

## Verification

Generate an instance and link both callbacks where required. Check the first interval, steady cadence, rate change during a pending period, disable just before expiry and repeated enable. Compare requested and measured periods. Verify that selecting a different peripheral routes both its update source and its vector.

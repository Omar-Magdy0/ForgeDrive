# Timer

Timer schedules periodic callbacks for a named instance. The portable API controls frequency and counting. A declared channel callback alone does not establish PWM, capture or pulse support. See [Host scheduling](Host/Host.md#timer) and [STM32 interrupts](STM32/STM32.md#timer).

## Types and macros

Each `timer.instances` entry supplies a unique `name`. The examples assume `Pulse`. [Generation](Driver.md#instances-and-ownership) creates a handle, instance ID and C++ alias. The current `FdTimerHandle` has no public configuration fields. Configure the instance through its operations.

`FdTimerInst` identifies a runtime instance. `FdTimerInst_Count` and `Fd::TimerBase::Count()` give the configured count. Use `FdTimerInst_Handle(Pulse)`, `FdTimer_Handle(FdTimerInst_Pulse)` or `Fd::Pulse::Handle()` for the same handle.

## Methods

All methods are [instance methods](Driver.md#method-kinds). For example, choose `FdTimer_Pulse_Enable(&Pulse, true)`, `FdTimerInst_Enable(Pulse, true)`, `FdTimer_Enable(FdTimerInst_Pulse, true)` or `Fd::Pulse::Enable(true)`. The alias is `Fd::Timer<FdTimerInst_Pulse>`.

| Operation | [Timer.h](@${fdBase}$@/fdlib/driver/Timer.h) entry point | Behavior |
|---|---|---|
| Initialize | `Fd::Pulse::Init(freq)` | Supply a positive, achievable integer rate in Hz before enabling. |
| Change rate | `Frequency(freq)` | Requests a new rate. The first affected interval depends on the backend. |
| Request a period | `PeriodNs(ns)` | For nonzero input, calls Frequency with integer `1000000000 / ns`. Zero returns 0 without changing the rate. |
| Start or stop | `Enable(bool)` | Enable once after initialization. A stop request provides no portable barrier against a pending callback. |

Both current implementations return zero from Init, Frequency and Enable. The generated C runtime dispatch also returns zero for an unknown ID. A zero result does not validate an instance, confirm a working interrupt or report the achieved rate.

## Events

See the [binding example](Driver.md#binding-events) for both definitions. The callback names come from [Timer.h](@${fdBase}$@/fdlib/driver/Timer.h).

| Event | Definition signature | Contract |
|---|---|---|
| Handle a period | `void FdTimerInst_Event(Pulse, OnPeriod)(void)` | Integrator-supplied C-linkage callback. Keep work bounded and defer blocking operations. |
| Handle a channel | `void FdTimerInst_Event(Pulse, OnChannel)(unsigned int channelNum)` | Supply when referenced by the backend. Check channel capabilities and numbering before use. |

## Usage

Provide callback definitions at link time. Initialize [Drv](Drv.md) and any state accessed by callbacks first.

```cpp
#include "Timer.h"

void StartPulse() {
    Fd::Pulse::Init(1000);
    Fd::Pulse::Enable(true);
}
```

A 250000 ns request gives 4000 Hz before backend quantization. Reject periods above one second at the caller because the conversion would produce zero Hz. Avoid frequencies above 1 GHz because a whole-nanosecond interval can become zero. Device limits can be much tighter.

Serialize initialization, rate changes and enable transitions with callback execution. Keep callback-owned data alive until the scheduler or interrupt source is quiescent. Neither repeated enables nor phase continuity across changes have a portable guarantee.

## Verification

Generate an instance and link both callbacks where required. Check the first interval, steady cadence, rate change during a pending period, disable just before expiry and repeated enable. Compare requested and measured periods. Verify that selecting a different peripheral routes both its update source and its vector.

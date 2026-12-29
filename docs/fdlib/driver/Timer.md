# Timer

Timer shares one up-counter between periodic updates, PWM, input capture and internal output compare. An omitted channel stays inactive. See [Host scheduling](Host/Host.md#timer) and [STM32 interrupts](STM32/STM32.md#timer).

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
| Start or stop | `Enable(bool)` | Enable after initialization. [Host](Host/Host.md#timer) suppresses pending callbacks on stop. STM32 can still deliver a pending interrupt. |

Init, Frequency and PeriodNs return `FdTimer_Ok` (0) on acceptance, `FdTimer_InvalidArgument` (1) for zero Hz or ns and `FdTimer_OutOfRange` (2) for periods above one second or unsupported rates. Rejection preserves the previous configuration and running state. Enable returns zero after initialization. Generated runtime dispatch returns zero for unknown IDs on the original methods. Check the instance separately. Acceptance indicates that the requested rate fits the backend. Actual cadence depends on integer rounding and callback execution.

| Operation | Arguments | Behavior |
|---|---|---|
| Read count or reload | `Counter(&value)`, `Reload(&value)` | Read the current count or inclusive maximum into a `uint32_t`. |
| Set count | `SetCounter(value)` | Move the counter without synthesizing an event. |
| Compare | `Compare(n, &value)`, `SetCompare(n, value)` | Read or write the PWM threshold or internal match count. |
| Capture | `Capture(n, &value)` | Read the latest captured count. Use a known edge before reading. |
| Channel operation | `Channel(n, en)` | Enable or disable a configured channel independently of its event setting. |
| Delivery | `UpdateEvent(en)`, `ChannelEvent(n, en)` | Control callbacks independently of counting and channel operation. |

Initialize first. Channels start enabled. Count and compare writes accept zero through reload inclusive. Invalid channels, incompatible operations and null outputs return `FdTimer_InvalidArgument`. Out-of-range writes return `FdTimer_OutOfRange`. All channels share the same prescaler and reload. After a frequency change, check thresholds against the new reload. A threshold above reload keeps PWM active. STM32 can signal a compare event at overflow in that case. PWM mode 1 is active while count is below compare, so zero gives 0% and compare divided by (reload plus one) gives the active fraction. Writes take effect immediately and may shorten or extend the current pulse.

## Configuration

The [generated reference](index.md#fddrvcfg-reference) lists defaults. This STM32F401 example uses TIM2 with a 1 MHz counter at an 84 MHz timer clock.

```python
drvCfg = {"Timer": {"instances": [{
    "name": "Pulse", "tim": 2, "irq": {"tim": 2}, "prescaler": 83,
    "channels": [
        {"channel": 1, "mode": "pwm", "gpio": {"pin": ("A", 0, "AF1_PP", None, "low")}},
        {"channel": 2, "mode": "capture", "event": True,
         "gpio": {"pin": ("A", 1, "AF1_PP", None, "low")}},
        {"channel": 3, "mode": "compare", "event": True},
    ],
}]}}
```

For periodic timing omit `channels`. For Host omit `tim`, `irq` and `gpio`. Internal compare uses no pin. Set `inverted` for active-low PWM or falling-edge capture. Capture `divider` selects every first, second, fourth or eighth edge. STM32 `filter` selects the four-bit IC filter code. Host accepts only zero. Check the package and board routing before using a listed alternate function.

## Events

See the [binding example](index.md#binding-events) for both definitions. The callback names come from [Timer.h](@${fdBase}$@/fdlib/driver/Timer.h).

| Event | Definition signature | Contract |
|---|---|---|
| Handle a period | `void FdTimerInst_Event(Pulse, OnPeriod)(void)` | Integrator-supplied C-linkage callback. Keep work bounded and defer blocking operations. |
| Handle a channel | `void FdTimerInst_Event(Pulse, OnChannel)(unsigned int channelNum)` | Supply for configured channels. The one-based number identifies a capture edge or a compare match, including PWM. |

Update delivery defaults on and channel delivery defaults off. Both event controls discard stale pending flags when changing delivery. Disabled events are never replayed. A callback already in progress can finish. STM32 snapshots enabled pending flags and acknowledges them before dispatching update then channels in configuration order. Host follows the same order for coincident scheduled matches. Coordinate changes with callbacks, especially if a callback reconfigures the timer.

## Usage

Provide callback definitions at link time. Initialize [Drv](Drv.md) and any state accessed by callbacks first.

```cpp
#include "Timer.h"

void StartPulse() {
    if (Fd::Pulse::Init(1000) != FdTimer_Ok) return;
    Fd::Pulse::Enable(true);
}
```

With the mixed configuration, set the PWM threshold before starting. Capture and compare callbacks share one static binding.

```cpp
void StartChannels() {
    if (Fd::Pulse::Init(1000) != FdTimer_Ok) return;
    Fd::Pulse::SetCompare(1, 250);
    Fd::Pulse::SetCompare(3, 500);
    Fd::Pulse::Enable(true);
}

void FdTimerInst_Event(Pulse, OnChannel)(unsigned int channel) {
    if (channel == 2) {
        uint32_t captured;
        Fd::Pulse::Capture(2, &captured);
        // Consume the timestamp here.
    }
}
```

A 250000 ns request gives 4000 Hz before backend quantization. With prescaler zero, update-only Host accepts 1 through 1000000000 Hz. Mixed Host timers require at least two ticks per period. STM32 divides the timer input clock by the requested Hz and rounds down to whole ticks. Divide the input clock by prescaler plus one before calculating the interval. The interval must fit 2 through 65536 ticks on a 16-bit timer or 2 through 4294967296 ticks on a 32-bit timer. A zero reload blocks counting. At 84 MHz, 1 Hz fits TIM2 but exceeds TIM10 capacity. Both reject rates above 42 MHz.

On Host, the driver serializes timer state changes with callback execution. On STM32, coordinate initialization and rate changes with interrupt execution. Keep callback-owned data alive until the scheduler or interrupt source is quiescent. Neither repeated enables nor phase continuity across changes have a portable guarantee.

## Verification

The [Timer DVP](../../Dvp/index.md#what-each-procedure-verifies) checks periodic rates, compare readback and channel event isolation. FDGEN tests advance the external SIL clock to check PWM transitions, captures, wraparound and simultaneous events. Verify physical duty, edge timing, overcapture and pin routing on the target separately.

Encoder mode, chaining, DMA, complementary outputs and advanced synchronization are deferred. Use MC3P for motor-control timing.

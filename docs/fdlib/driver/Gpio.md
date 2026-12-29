# FdGpio

[GPIO declarations](@${fdBase}$@/fdlib/driver/Gpio.h) define one statically configured digital pin per instance. Use the [generated C and C++ bindings](index.md#calling-a-method) for reads, output control and optional input notifications. Dedicated peripherals retain ownership of their pins.

## Configuration

Select the configuration for the target in `FdDrvCfg.py`.

```python
# STM32F4
drvCfg = {"Gpio": {"instances": [
  {"name": "Button", "gpio": {"pin": ("B", 5, "IN", "PU", "low")},
   "trigger": "falling", "irq": {"gpio": 2}},
  {"name": "Power", "gpio": {"pin": ("B", 8, "OUT_PP", None, "low")},
   "initial": False},
  {"name": "ResetLine", "gpio": {"pin": ("B", 9, "OUT_OD", "PU", "low")},
   "initial": True},
]}}
```

```python
# Host
drvCfg = {"Gpio": {"instances": [
  {"name": "Button", "mode": "IN", "initial": True, "trigger": "falling"},
  {"name": "Power", "mode": "OUT_PP"},
  {"name": "ResetLine", "mode": "OUT_OD", "initial": True},
]}}
```

The STM32 tuple specifies port, pin, mode, pull and speed. Inputs use `IN` with `None` for floating, `PU` for pull-up or `PD` for pull-down. Use `low` or `None` for input speed. Outputs use `OUT_PP` for push-pull or `OUT_OD` for open-drain. A high open-drain command releases the line. Supply a suitable pull-up. Output speeds are `low`, `medium`, `high` and `veryHigh`. PC13–15 outputs require low speed and the board must respect the device's current and load limits.

The initial level defaults to low. STM32 preloads the output latch through BSRR before selecting output mode during `FdDrv_Init(&DRV)`. The external circuit determines the level before initialization. Host starts at the specified virtual level, including inputs.

STM32F4 supports ports A–C within the generator's package checks. For package code X, use pins available on the smaller packages. Check the board for oscillator, debug and other reserved pins. FDGEN rejects duplicate pins across all drivers. Interrupt inputs additionally reserve the EXTI line corresponding to the pin number, including across ports, Hall inputs and encoder index inputs.

## Operation

```c
#include "Gpio.h"

void FdGpioInst_Event(Button, OnChange)(void) {
  bool high = FdGpioInst_Read(Button);
  (void)high;
}

void StartPins(void) {
  FdGpioInst_Init(Power);
  FdGpioInst_Init(Button);
  FdGpioInst_Set(Power);
}
```

Call `FdDrv_Init(&DRV)` before using STM32 pins. `Init()` restores the configured output level or arms configured input events. `Deinit()` restores the output level or disables events and clears pending flags. Neither changes pin mode. Reads and output operations remain available after deinitialization.

- `Read()` samples the live pin. STM32 reads IDR, so an externally held open-drain line can read low after a high command. Host observes the virtual level without electrical loading.
- `Write(high)`, `Set()`, `Clear()` and `Toggle()` return true on outputs and false on inputs. STM32 writes use one BSRR store. Toggle reads the output latch and writes BSRR under the driver interrupt guard. This serializes toggles against tasks and ordinary maskable interrupts. External register writers and DMA require separate coordination.
- Host `Input(high)` injects a level only on inputs. It works before initialization and while events are disabled. An unchanged level generates no event. The driver guard serializes virtual operations and callbacks. The caller supplies the stimulus context, normally the simulation producer.

## Interrupt delivery

Set `trigger` to `rising`, `falling` or `both`. The default `none` disables interrupt support. STM32 requires `irq={"gpio": priority}` only for interrupt inputs. Priorities range from 0 to 15. The lowest numeric request governs a shared vector.

Define one `OnChange(void)` event for each interrupt input. STM32 invokes it in interrupt context after acknowledging the instance's enabled pending bit. The generated vector calls each registered handler. Each clears only its own bit by writing one to EXTI PR. Multiple edges on one line can coalesce before service. The callback indicates a qualifying interrupt. A subsequent read reports the current level, which may differ from the triggering level.

Host dispatches synchronously from `Input` under the recursive driver guard. Keep callbacks bounded and nonblocking. `ChangeEvent(false)` masks delivery and clears pending state. Re-enabling clears stale state before unmasking. Repeating the current setting preserves pending work. The method returns false for inactive or unconfigured inputs and outputs. Serialize lifecycle operations with callback execution. A callback already dispatched can finish after a higher-priority context disables delivery.

The [GPIO procedure](../../Dvp/index.md) checks output levels and edge counts. Host tests exercise concurrent toggles and injection. FDGEN tests use simulated registers to check shared-vector acknowledgment. Physical timing and electrical behavior require board measurements.

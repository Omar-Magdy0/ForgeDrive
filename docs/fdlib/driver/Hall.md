# FdHall

[Hall.h](@${fdBase}$@/fdlib/driver/Hall.h) exposes three digital inputs through the [generated instance API](index.md#calling-a-method). A occupies bit 2, B bit 1 and C bit 0. All eight states are observable, including 0 and 7. The application owns sector order, direction, alignment and commutation.

## Configuration

Select one configuration in `FdDrvCfg.py`.

```python
# Host
drvCfg = {"Hall": {"instances": [{"name": "Rotor"}]}}
```

```python
# STM32F4
drvCfg = {"Hall": {"instances": [{
  "name": "Rotor", "irq": {"hall": 2},
  "gpio": {signal: ("B", pin, "IN", "PU", "low") for signal, pin in zip("abc", (5, 6, 7))},
}]}}
```

FDGEN accepts ports A, B and C on supported STM32F4 packages. For an unspecified package code X, use pins available on the smaller packages. STM32F4 uses both edges on three distinct EXTI lines. FDGEN checks pin ownership and line numbers across Hall and encoder index inputs. A shared vector uses the lowest numeric priority requested. Use one GPIO port for a single IDR snapshot. Across ports the driver reads each port once in sequence, so simultaneous changes may yield an intermediate state. Provide clean signals and allow enough time between transitions for interrupt service. Pending edges can coalesce.

## Operation

Call `FdDrv_Init(&DRV)` before initializing instances. Define one callback per instance. This example leaves application policy in `Commutate`.

```c
#include "Hall.h"

void Commutate(uint8_t previous, uint8_t current);

void FdHallInst_Event(Rotor, OnChange)(uint8_t previous, uint8_t current) {
  Commutate(previous, current);
}

void StartRotor(void) {
  FdHallInst_Init(Rotor);
  uint8_t initial = FdHallInst_Read(Rotor);
  // Use initial for startup alignment.
  (void)initial;
}
```

- `Init()` samples the baseline and enables delivery without a startup callback. A transition can arrive before the caller resumes. Prepare callback state first.
- `Read()` samples the live state even while delivery is disabled. It leaves the callback baseline intact.
- `ChangeEvent(false)` masks delivery. Re-enabling discards stale flags and samples a fresh baseline. Repeating the same setting has no effect. `Deinit()` disables delivery. Serialize lifecycle changes with stimulus and callbacks.
- `OnChange(previous, current)` runs in the STM32 ISR after acknowledging only pending, enabled instance lines and updating the baseline. Equal samples suppress duplicate notifications. Host calls it synchronously from `Input(state)` under the recursive driver guard. Keep callbacks bounded and avoid blocking.
- Host `Input(state)` accepts 0–7 before initialization and during operation. It returns false for larger values without changing the state. One injection changes all three bits together.

Reads and event control are safe from tasks and ordinary maskable interrupts. A callback already dispatched can finish after a higher-priority context disables delivery. Host tests exercise both directions, invalid states and duplicate suppression. The [DVP procedure](../../Dvp/index.md) supplies a physical stimulus sequence for target checks.

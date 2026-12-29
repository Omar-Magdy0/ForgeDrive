# FdEncoder

[Encoder.h](@${fdBase}$@/fdlib/driver/Encoder.h) provides a 16-bit position modulo 65536. STM32F4 uses timer encoder mode 3, counting both edges of both phases. One complete quadrature cycle advances four counts. With normal polarity the A/B sequence 00, 10, 11, 01, 00 increments. The reverse sequence decrements. Inverting A reverses the sign.

## Configuration

```python
# Host
drvCfg = {"Encoder": {"instances": [{"name": "Shaft", "index": True}]}}
```

```python
# STM32F4
drvCfg = {"Encoder": {"instances": [{
  "name": "Shaft", "tim": 2, "filter": 0, "inverted": False,
  "index": True, "irq": {"index": 2},
  "gpio": {"a": ("A", 0, "AF1_PP", "PU", "low"),
           "b": ("A", 1, "AF1_PP", "PU", "low"),
           "z": ("B", 5, "IN", "PU", "low")},
}]}}
```

Omit `index` or set it false and omit `z` and the index IRQ for A/B only. FDGEN reserves the complete timer, validates CH1 and CH2 routes and rejects collisions with other encoders, Timer and Mc3p PWM. TIM1–5 are supported when present. The same 0–15 hardware input filter code applies to both channels. Zero disables filtering. Choose a code compatible with the maximum edge rate and timer clock. Z uses rising-edge EXTI without timer filtering.

## Operation

Call `FdDrv_Init(&DRV)` first. `Init()` starts at zero and enables configured index delivery. `Deinit()` stops counting and disables delivery. Serialize lifecycle changes with stimulus and callbacks.

```c
#include "Encoder.h"

void FdEncoderInst_Event(Shaft, OnIndex)(uint16_t position) {
  (void)position;
  FdEncoderInst_Reference(Shaft, 0);
}

int32_t Displacement(uint16_t previous) {
  uint16_t delta = (uint16_t)(FdEncoderInst_Read(Shaft) - previous);
  return delta < 32768U ? (int32_t)delta : (int32_t)delta - 65536;
}
```

- `Read()` returns the counter plus a software offset. The counter wraps from 65535 to 0 and underflows from 0 to 65535. Signed displacement and direction are unambiguous when net motion between samples has magnitude below 32768 counts.
- `Reference(position)` sets the reported position at the instant of the counter sample. It updates only the offset, preserving motion during the update. Use zero to reset. Reads and reference changes use the driver critical section and are safe in tasks and ordinary maskable interrupts.
- `IndexEvent(enable)` controls index delivery independently of counting. It returns false without an active index input. Re-enabling clears stale flags. `OnIndex(position)` receives the position sampled during interrupt service after acknowledgment. This is neither a hardware edge latch nor an automatic reset. Multiple pulses can coalesce. Keep the callback bounded. A higher-priority context can interrupt an already dispatched callback.
- Host `Move(int32_t steps)` applies signed decoded counts modulo 65536. `Index()` injects a rising pulse and calls the callback synchronously under the recursive driver guard when enabled. Both reject inactive instances. `Index()` also rejects missing index inputs. Host models decoded motion, with no electrical filtering or edge timing.

Host tests cover rollover, reversal, concurrent reads and callback referencing. See the [DVP procedure](../../Dvp/index.md) for target stimulus and acceptance checks.

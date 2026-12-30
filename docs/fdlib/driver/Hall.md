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
  "name": "Rotor", "tim": 3, "irq": {"hall": 2},
  "gpio": {signal: ("B", pin, "AF2_PP", "PU", "low") for signal, pin in zip("abc", (4, 5, 0))},
}]}}
```

FDGEN reserves TIM2, TIM3, TIM4 or TIM5 where present, its IRQ and three package-valid AF pins in channel order. Use one port for a single IDR snapshot. PB4 can conflict with JTAG. Check board wiring before use.

## Operation

Call `FdDrv_Init(&DRV)` before `Init()`. Initialization enables delivery, samples a baseline and sets delay to zero. `Read()` returns live pins even when disabled. `ChangeEvent(false)` cancels pending work. Re-enabling samples a fresh baseline and preserves the programmed delay. `Deinit()` disables delivery.

Define `FdHallInst_Event(Rotor, OnChange)(uint8_t previous, uint8_t current, uint32_t elapsedUs)`. The interval counts whole microseconds between qualified edges. The first edge after arming, a counter wrap at 65,536 µs or a capture overrun yields `FdHall_UnknownInterval`. Both 16-bit and 32-bit timers use this range. Equal XOR parity produces no edge, so simultaneous changes of two bits can be invisible. All eight states are observable. Keep the pins stable through qualification and ISR sampling. Edges can coalesce under interrupt overload.

`SetDelay(delayUs)` accepts 0 through 65,534 µs and returns false without changing the setting outside that range. Zero disables delayed delivery. The next qualified edge latches the setting. A later edge replaces the pending event. Define `FdHallInst_Event(Rotor, OnCommutation)(void)` to consume the one-shot event. The default callback is empty. Keep callbacks bounded. Allow enough time for interrupt service before the next edge and use delays longer than capture ISR latency.

STM32F4 combines TI1–3 with TI1S. TI1F_ED selects both edges of the filtered XOR. TRC captures CNT in CCR1 and slave reset restarts the counter and transfers the CCR2 preload. URS limits UIF to overflow. Channel 2 uses PWM mode 2 internally with no output pin or trigger routing. The timer clock must be an integer multiple of 1 MHz. See [RM0368](https://www.st.com/resource/en/reference_manual/DM00096844.pdf) and [RM0090](https://www.st.com/resource/en/reference_manual/dm00031020.pdf).

## Filtering

Set `filterNs` to zero (default) or the nominal qualification time rounded to the nearest nanosecond. With the standard 84 MHz timer clock and CKD divide by one, the available IC1F codes in order from 1 to 15 are

| Sampling divisor | Consecutive samples |
| --- | --- |
| 1 | 2, 4, 8 |
| 2, 4, 8 | 6, 8 |
| 16 | 5, 6, 8 |
| 32 | 5, 6, 8 |

For divisor D and N samples, the nominal time is N × D / 84 MHz. Sampling phase gives approximately (N − 1) to N sample periods of latency plus input synchronization. For example, 1524 ns selects eight samples at 5.25 MHz, about 1333–1524 ns. FDGEN rejects unmatched durations. Filtered operation requires the standard clock at initialization.

Host `Input(state)` accepts 0–7 and rejects larger values. Initialize SilTick before use. Unfiltered callbacks run synchronously. Filtering models the nominal stable XOR duration using simulation time. A return to the previous parity cancels qualification. Delayed callbacks use the same clock and run under the recursive driver guard.

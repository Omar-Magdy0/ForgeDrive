# Timer procedures

Follow the [build guide](index.md) first. [Configuration](@${fdBase}$@/Dvp/Timer/config.py) instantiates the same procedure twice. [Source selection](@${fdBase}$@/Dvp/Timer/Sources.cmake) keeps each generated timer private. Start the selected executable in one terminal and run the verifier in another. The [feedback test](@${fdBase}$@/Dvp/Timer/test_timer.py) compares the same sample data across simulated TCP and USB endpoints.

```sh
# Terminal 1
./Dvp/build/host/debug/bin/dvp_timer2
# Terminal 2
python3 tools/fd.py Dvp run --host --firmware dvp_timer2
```

For Timer 3 use `dvp_timer3` in both commands. For a deployed board use `--usb` and the deployed firmware label.

On Host expect counts of 0, 200, 400 and 0. [SilTick](../fdlib/driver/Host/Host.md) runs in external mode on the procedure thread. Timer events and driver milliseconds advance together during explicit intervals. While waiting for a command the simulated clock pauses, so only the PC verifier enforces a wall-clock frame timeout. Both Host targets use the same scheduling model. They verify the executable boundary and generated API, without modeling physical timer routing or clock accuracy.

## Observations

[Timer.cpp](@${fdBase}$@/Dvp/Timer/Timer.cpp) uses the generated [Timer API](../fdlib/driver/Timer.md) for `Pulse`. TIM-2 selects TIM2 and TIM-3 selects TIM3 on STM32. A single callback increments a static 32-bit counter. The foreground samples its unsigned difference over a nominal 100 ms after 5 ms settling. The settling interval allows a pending Host event to drain. STM32 waits on the driver millisecond counter, so the ranges allow tick quantization. Counts measure callback delivery against the local time base. Absolute frequency requires an independent reference.

| Operation | Accepted callback count |
|---|---|
| Initialize at 2000 Hz, still disabled | 0 |
| Enable | 195–205 |
| Request 4000 Hz | 390–410 |
| Disable | 0 |

**Known STM32 discrepancies.** The [update interrupt source](../fdlib/driver/STM32/STM32.md#timer) is hardcoded to TIM1. TIM2 and TIM3 can therefore report zero callbacks while enabled. [Timer.c](@${fdBase}$@/fdlib/driver/stm32/Timer.c) also programs prescaler zero while passing one to [the reload macro](@${fdBase}$@/thirdparty/stm32/f4/STM32F4xx_HAL_Driver/Inc/stm32f4xx_ll_tim.h), which divides by the argument plus one. This can double the rate once interrupts work. Investigate failed counts against the vector, enable bit, prescaler and reload. The procedure keeps the requested rates as its reference.

The procedure requests disable before returning after completion, abort or error. It drives no timer output pins. The STM32 wait deadline depends on a functioning SysTick. A stalled processor or clock requires independent recovery. Keep hazardous loads disabled.

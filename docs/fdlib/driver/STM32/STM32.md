# STM32 driver backend

The STM32 backend specializes [portable operations](../index.md) using device metadata, vendor headers and platform templates. A family listed in [Dev.py](../../../../fdlib/driver/stm32/Gen/Dev.py) establishes metadata only. Check the specific device, available templates and generated output together.

## How the backend specializes drivers

1. [Platform setup](../../../../fdlib/driver/stm32/Gen/Gen.py) uses the [header parser](../../../../fdlib/driver/Gen/CParse.py) to extract CMSIS definitions, including IRQ names and peripheral instances. Family metadata supplies properties such as DMA architecture. Check the selected header path on case-sensitive filesystems.
2. Platform helpers expose resource information to Jinja. Templates such as [Mc3p.c](../../../../fdlib/driver/stm32/Mc3p.c) request clocks, interrupt priorities and handler bindings through FDGEN directives.
3. STM32 registers `CLK_EN`, `IRQ_EN` and `IRQ_BIND` with the [common scanner](../index.md#post-render-directives). After rendering, `EmitGpio` appends GPIO setup to `System.c` so the scan includes its clock requests. STM32 keeps the lowest numeric priority for each IRQ. `EmitSystem` writes clock enables, NVIC setup and one vector per IRQ with callbacks in discovery order. Inspect the generated [system layer](../../../../fdlib/driver/stm32/System.c) alongside each peripheral implementation. Check interrupt vectors, shared IRQ dispatch, GPIO alternate functions and DMA request routing against the selected device.

GPIO speed and DMA priority use `low`, `medium`, `high` or `veryHigh`. The STM32F4 backend emits `LL_GPIO_SPEED_FREQ_VERY_HIGH` for GPIO and `LL_DMA_PRIORITY_VERYHIGH` for DMA. Keep hardware identifiers such as `AF10_PP` and `DMA1_STREAM0_CH1` unchanged.

## Drv

[Drv.c](../../../../fdlib/driver/stm32/Drv.c) configures system clocks, priority grouping, peripheral clocks, NVIC and GPIO. With a handle it sets `adc2Vlt` to 3.3/4095 V per count and leaves `adcRefVlt` untouched. This differs from [Host](../Host/Host.md#drv). The PWR clock is enabled before system clock configuration accesses voltage scaling. The shared FdDrv_Delay waits for elapsed [driver milliseconds](../Drv.md#millisecond-clock). Keep the producer runnable during waits.

The [SysTick backend](@${fdBase}$@/fdlib/driver/stm32/Systick.c) is generated only when the application selects [SysTick](../Drv.md#systick). It uses SystemCoreClock and the 24-bit reload register. At 84 MHz, whole-millisecond periods from 1 through 199 fit. Deinitialization disables the timer and clears the pending exception.

System clock setup leaves SysTick available. FdDrv_Init initializes the millisecond counter. The application supplies the elapsed milliseconds from its own time source, such as the [FreeRTOS tick hook](../../../ForgeDriveMC/index.md#timing-and-deployment).

The generated [System.c](@${fdBase}$@/fdlib/driver/stm32/System.c) overrides ST’s weak HAL_GetTick and HAL_Delay functions for every peripheral. HAL_GetTick reads FdDrv_TickMs. HAL_Delay forwards its argument unchanged to [FdDrv_Delay](../Drv.md#millisecond-clock), which handles the partial first tick and maximum delay on every target. The [USB middleware](@${fdBase}$@/fdlib/driver/stm32/usbd/usbd_conf.c) calls HAL_Delay directly.

Start the driver tick producer before USB initialization or any HAL operation that uses a timeout. HAL_IncTick updates ST’s separate counter and cannot advance these waits. Keep the producer runnable during HAL calls.

[AtomicStart](../Drv.md#critical-sections) saves PRIMASK, disables interrupts and restores the saved mask on exit. Keep sections short and nested in reverse acquisition order. Interrupt masking does not stop DMA. For cycle measurements, check `FDDRV_CCNT_AVAILABLE` before using the DWT counter.

Drv.h selects DWT cycle counting from the generated STM32 Cortex-M3, M4 or M7 target. CMSIS include order has no effect. CCntInit enables tracing, resets CYCCNT and enables counting. CCntFreq returns SystemCoreClock in Hz. The STM32F401XC default clock setup selects the HSE-fed PLL and sets SystemCoreClock to 84 MHz. On other cores initialization is a no-op and both reads return zero.

On the board, initialize the counter after clock setup, sample it twice around a known interval and compare the unsigned difference against the clock frequency. Record the actual clock source, frequency and count delta.

## Timer

[Timer.c](../../../../fdlib/driver/stm32/Timer.c) takes the peripheral number from `Timer.instances[].tim` and the requested vector priority from `irq.tim`. Initialization selects up-counting with prescaler zero and auto-reload preload. Frequency writes the reload value, generates an update and clears its flag. Enable controls the selected counter. Check the actual input clock, divider and reload width against the [requested period](../Timer.md).

Initialization validates the reload before changing hardware and enables the update interrupt on the selected timer. Frequency applies the same limits before writing the reload register.

The handler clears the update flag before OnPeriod. It checks CC1 through CC4 and calls OnChannel with indices 1–4 without clearing those flags in this handler. The template does not configure capture or PWM channels. Supply referenced callback symbols even if channel events are unused.

## Usbxch

[Usbxch.c](../../../../fdlib/driver/stm32/Usbxch.c) initializes fixed TX and RX arrays sized by `txBufSz` and `rxBufSz` per instance. Each [C ring](@${fdBase}$@/fdlib/fd/CRing.h) uses a 16-bit capacity and leaves one slot empty. Use 2 through 65535 bytes for TX and 65 through 65535 bytes for RX. The USB device and class context are shared. Initialization failures call Error_Handler.

- **TX** has one foreground producer and a USB completion consumer. Write enqueues the whole request or returns zero for insufficient room, provided the length fits 16 bits. Larger lengths narrow before reservation. Update or Flush attempts to start the first contiguous span. Flush returns 1 if already busy and otherwise 0, even if no transfer starts. Completion releases that span and attempts the next. A failed start leaves bytes queued.
- **RX** uses one 64-byte packet buffer in the [XCH class](../../../../thirdparty/stm32/usbd/Class/XCH/Src/usbd_xch.c). Completion copies the packet into one or two ring spans and publishes it once. A partial foreground commit retains the suffix. The length check uses current occupancy, so the caller must still enforce the original reservation bound.
- **Backpressure** leaves the endpoint unarmed when fewer than 64 bytes are free. Read, ReadCommit, Clear and Update retry under the driver critical section. The class tracks an outstanding receive to prevent duplicate arms. On STM32F401XC the full-speed OTG HAL disables DMA and uses the receive FIFO. Its OUT transfer setup rounds a short or zero request up to a full packet, so every arm supplies a complete packet buffer.
- **Reset** cancels endpoint ownership while retaining unconfirmed TX bytes. Connected tests the configured device state. After reconfiguration, Update or Flush can retry pending bytes. Clear discards queued RX and unsent TX while preserving an active TX span and leaving the armed receive operation intact.

## MC3P

See [MC3P on STM32](Mc3p.md) for synchronized acquisition and known implementation gaps. Cross-compilation checks the selected declarations and linkage. Verify clock rates, pin routing, interrupt timing and peripheral behavior separately.

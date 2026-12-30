# STM32 driver backend

The STM32 backend specializes [portable operations](../index.md) using device metadata, vendor headers and platform templates. A family listed in [Dev.py](../../../../fdlib/driver/stm32/Gen/Dev.py) establishes metadata only. Check the specific device, available templates and generated output together.

## How the backend specializes drivers

1. [Platform setup](../../../../fdlib/driver/stm32/Gen/Gen.py) uses the [header parser](../../../../fdlib/driver/Gen/CParse.py) to extract CMSIS definitions, including IRQ names and peripheral instances. Family metadata supplies properties such as DMA architecture. Check the selected header path on case-sensitive filesystems.
2. Platform helpers expose resource information to Jinja. Templates such as [Mc3p.c](../../../../fdlib/driver/stm32/Mc3p.c) request clocks, interrupt priorities and handler bindings through FDGEN directives.
3. STM32 registers `CLK_EN`, `IRQ_EN` and `IRQ_BIND` with the [common scanner](../index.md#post-render-directives). After rendering, `EmitGpio` appends GPIO setup to `System.c` so the scan includes its clock requests. STM32 keeps the lowest numeric priority for each IRQ. `EmitSystem` writes clock enables, NVIC setup and one vector per IRQ with callbacks in discovery order. Inspect the generated [system layer](../../../../fdlib/driver/stm32/System.c) alongside each peripheral implementation. Check interrupt vectors, shared IRQ dispatch, GPIO alternate functions and DMA request routing against the selected device.

[Resource collection](@${fdBase}$@/fdlib/driver/Gen/Drv.py) tracks each peripheral's physical pins. The generated system setup configures those pins and their alternate functions. [Gpio](../Gpio.md) claims pins for application I/O. Dedicated drivers claim their own pins directly.

The STM32 generator validates EXTI line ownership independently of physical pin ownership. [Gpio](../Gpio.md) and [Encoder](../Encoder.md) use the same [EXTI template](@${fdBase}$@/fdlib/driver/stm32/Gen/Exti.j2) for routing, masking and acknowledgment. Each handler checks its enabled pending bits and clears only those bits. [Hall](../Hall.md) uses a dedicated timer IRQ. The encoder samples its counter under the interrupt guard. Callbacks run after the guard restores the previous interrupt mask. FDGEN emits direct calls in the shared vector.

GPIO speed and DMA priority use `low`, `medium`, `high` or `veryHigh`. The STM32F4 backend emits `LL_GPIO_SPEED_FREQ_VERY_HIGH` for GPIO and `LL_DMA_PRIORITY_VERYHIGH` for DMA. Keep hardware identifiers such as `AF10_PP` and `DMA1_STREAM0_CH1` unchanged.

## Drv

[Drv.c](../../../../fdlib/driver/stm32/Drv.c) configures system clocks, priority grouping, peripheral clocks, NVIC and GPIO. Startup initializes both [ADC reference fields](../Adc.md). The PWR clock is enabled before system clock configuration accesses voltage scaling. The shared FdDrv_Delay waits for elapsed [driver milliseconds](../Drv.md#millisecond-clock). Keep the producer runnable during waits.

The [SysTick backend](@${fdBase}$@/fdlib/driver/stm32/Systick.c) is generated only when the application selects [SysTick](../Drv.md#systick). It uses SystemCoreClock and the 24-bit reload register. At 84 MHz, whole-millisecond periods from 1 through 199 fit. Deinitialization disables the timer and clears the pending exception.

System clock setup leaves SysTick available. FdDrv_Init initializes the millisecond counter. The application supplies the elapsed milliseconds from its own time source, such as the [FreeRTOS tick hook](../../../ForgeDriveMC/index.md#timing-and-deployment).

`SystemDelayUs` burns core cycles for peripheral startup after clock configuration. It uses `FD_CPU_CLK` (`SystemCoreClock`) and rounds up to a whole number of two-instruction Cortex-M4 loop iterations. Each decrement and conditional branch costs at least two cycles together. The delay works with interrupts masked and before the millisecond tick starts. At 84 MHz, 3 µs requires at least 126 iterations and 10 µs requires at least 420. Flash stalls and interrupts can extend the wait.

The generated [System.c](@${fdBase}$@/fdlib/driver/stm32/System.c) overrides ST’s weak HAL_GetTick and HAL_Delay functions for every peripheral. HAL_GetTick reads FdDrv_TickMs. HAL_Delay forwards its argument unchanged to [FdDrv_Delay](../Drv.md#millisecond-clock), which handles the partial first tick and maximum delay on every target. The [USB middleware](@${fdBase}$@/fdlib/driver/stm32/usbd/usbd_conf.c) calls HAL_Delay directly.

Start the driver tick producer before USB initialization or any HAL operation that uses a timeout. HAL_IncTick updates ST’s separate counter and cannot advance these waits. Keep the producer runnable during HAL calls.

[AtomicStart](../Drv.md#critical-sections) saves PRIMASK, disables interrupts and restores the saved mask on exit. Keep sections short and nested in reverse acquisition order. Interrupt masking does not stop DMA. For cycle measurements, check `FDDRV_CCNT_AVAILABLE` before using the DWT counter.

Drv.h selects DWT cycle counting from the generated STM32 Cortex-M3, M4 or M7 target. CMSIS include order has no effect. CCntInit enables tracing, resets CYCCNT and enables counting. CCntFreq returns SystemCoreClock in Hz. The STM32F401XC default clock setup selects the HSE-fed PLL and sets SystemCoreClock to 84 MHz. On other cores initialization is a no-op and both reads return zero.

On the board, initialize the counter after clock setup, sample it twice around a known interval and compare the unsigned difference against the clock frequency. Record the actual clock source, frequency and count delta.

## Timer

[Timer.c](../../../../fdlib/driver/stm32/Timer.c) uses the APB timer clock, a 16-bit prescaler and the device counter width. On STM32F401, TIM2 and TIM5 have 32-bit counters. TIM1–5 expose four channels, TIM9 two and TIM10/11 one. FDGEN checks peripheral presence, channel limits and supported pin mappings. TIM1 enables main outputs and binds update and capture/compare vectors separately. Shared vectors dispatch each registered handler.

The handler masks status by interrupt enables and configured sources. Writing the complement of the pending mask clears only those flags under STM32 write-zero-to-clear semantics. Disabled sources can retain flags until delivery is changed. Reading a capture CCR also acknowledges its capture flag. Avoid polling while relying on interrupt delivery. Only the latest capture is available. Overcapture flags are outside the dispatch mask and the driver does not report lost edges. See [Timer](../Timer.md).

## Usbxch

[Usbxch.c](../../../../fdlib/driver/stm32/Usbxch.c) initializes fixed TX and RX arrays sized by `txBufSz` and `rxBufSz` per instance. Each [C ring](@${fdBase}$@/fdlib/fd/CRing.h) uses a 16-bit capacity and leaves one slot empty. Use 2 through 65535 bytes for TX and 65 through 65535 bytes for RX. The USB device and class context are shared. Initialization failures call Error_Handler.

- **TX** has one foreground producer and a USB completion consumer. Write enqueues the whole request or returns zero for insufficient room, provided the length fits 16 bits. Larger lengths narrow before reservation. Update or Flush attempts to start the first contiguous span. Flush returns 1 if already busy and otherwise 0, even if no transfer starts. Completion releases that span and attempts the next. A failed start leaves bytes queued.
- **RX** uses one 64-byte packet buffer in the [XCH class](../../../../thirdparty/stm32/usbd/Class/XCH/Src/usbd_xch.c). Completion copies the packet into one or two ring spans and publishes it once. A partial foreground commit retains the suffix. The length check uses current occupancy, so the caller must still enforce the original reservation bound.
- **Backpressure** leaves the endpoint unarmed when fewer than 64 bytes are free. Read, ReadCommit, Clear and Update retry under the driver critical section. The class tracks an outstanding receive to prevent duplicate arms. On STM32F401XC the full-speed OTG HAL disables DMA and uses the receive FIFO. Its OUT transfer setup rounds a short or zero request up to a full packet, so every arm supplies a complete packet buffer.
- **Reset** cancels endpoint ownership while retaining unconfirmed TX bytes. Connected tests the configured device state. After reconfiguration, Update or Flush can retry pending bytes. Clear discards queued RX and unsent TX while preserving an active TX span and leaving the armed receive operation intact.

## Processor faults and retained diagnostics

The STM32 System backend handles NMI, HardFault, MemManage, BusFault and UsageFault. Fault entry switches to a dedicated emergency stack, invokes the weak application hook `FdDrv_OnFatalFault`, captures a versioned `.noinit` crash record, and requests NVIC reset. The generated driver links its supplemental fragment after the device script. The fragment derives the RAM bounds from the selected MEMORY region. Capture checks EXC_RETURN, stacking errors, alignment and the complete basic or supported floating-point frame, including any alignment word. ARM-specific HFSR/CFSR details are available through indexed fields and MMFAR/BFAR are retained only when their validity bits are set.

`FdDrv_OnFatalFault` has no fdlib dependency on optional peripherals or applications. It executes with interrupts and normal scheduling policies unavailable or unsafe. Applications may override it for direct hardware shutdown or a similarly bounded safety action. ForgeDriveMC overrides the hook in `Sys.cpp` and calls the Mc3p-owned static emergency shutdown primitive. NMI preemption reuses the existing emergency-stack/active-fault path and does not reswitch or overwrite an active emergency stack.

The crash record is invalidated before capture and marked valid only after the record checksum is complete. The checksum excludes the validity marker. A recognizable record with a failed validity, version or checksum check makes the status read fail until the record is cleared. Supported reset flags are copied back from RCC at startup and the reset flags are cleared.

## MC3P

See [MC3P on STM32](Mc3p.md) for synchronized acquisition and known implementation gaps. Cross-compilation checks the selected declarations and linkage. Verify clock rates, pin routing, interrupt timing and peripheral behavior separately.

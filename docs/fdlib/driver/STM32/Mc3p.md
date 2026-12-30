# MC3P on STM32

Read the [portable contract](../Mc3p.md) first. This page describes the current [STM32 template](../../../../fdlib/driver/stm32/Mc3p.c) and [configuration processing](../../../../fdlib/driver/Gen/Mc3p.py). The observations below concern generated code. Hardware behavior remains unverified.

## Resource mapping

Each entry in `Mc3p.instances` combines an instance name with the following groups. The keys replace the earlier guide's separate `tim` and `adc` objects.

| Input | Interpretation |
|---|---|
| `pwm.tim`, `pwm.uh` through `pwm.wl` | Timer number and six U/V/W high/low outputs. Each output uses (active level, channel). High sides must form a permutation of channels 1–3. Each low side uses the negative of its matching high-side channel. The template selects compare registers through the high-side channel numbers. |
| `gpio` | Signal name to (port, pin, mode, pull, speed). Match PWM and external analog names to their physical pins. |
| `analog.adc`, `analog.inj` | ADC number and synchronized signal map. Entries use (channel, sampling cycles). Include `vsbus`, phase voltages `vsu`, `vsv`, `vsw` and the measured currents. |
| `analog.bg`, `dma.bg` | Regular scan entries in conversion order and a (DMA resource, priority) pair interpreted by the [MC3P generator](../../../../fdlib/driver/stm32/Gen/Mc3p.py). Keep the count within the eight-entry buffer. |
| `irq.sync`, `irq.tim`, `irq.bg` | Priorities for ADC, timer update and background DMA. Check the generated vector bindings. |

The STM32F401 configurations use TIM1, ADC1 and DMA2 stream 0 channel 0. FDGEN also accepts DMA2 stream 4 channel 0. It rejects other timer and ADC selections, missing phase inputs, unsupported topologies and background maps outside 1 through 8 entries. STM32F4 accepts channels 0–18 and sampling times of 3, 15, 28, 56, 84, 112, 144 or 480 cycles. Calibration and SVM use the current entries in configuration order. Check board wiring against the declared pins. ForgeDriveMC maps PA5 to current U, PA6 to temperature and PA7 to the potentiometer.

## Timing and measurement paths

- **PWM** uses a center-aligned timer and OC4 reference for TRGO. Phase duties are clamped to the cached bounds, multiplied by the auto-reload value and shifted right by 15. ReconfigurePwm refreshes the timer period, deadtime, cached bounds and compensation magnitude. It does not recompute the current threshold.
- **Synchronized scans** use a rising injected trigger. The ADC handler clears the completion flag and calls OnSyncScan. Rank 1 provides bus voltage. SVM reads phase currents from following ranks. Trap reads back EMF from rank 2 and bus current from rank 3. Match the destination to the completed conversion before changing modes.
- **Background scans** are software-started regular conversions. Circular halfword DMA writes one scan into bgData in map order and calls OnBgScan on transfer completion. Before enabling the stream the driver checks the destination register against the address of the first element and the transfer count against the scan length. Both callbacks execute in interrupt context.
- **Offset calibration** runs before timer startup when offsetCalib is enabled. It polls software conversions of the configured current channels and averages 2 raised to `currentSensing.calSplLog2` samples (default exponent 10). It updates current offsets, restores ADC registers and requests Float. The completion wait has no timeout.
- **Software fault** uses the configured TIM1/TIM8 instance's `TIMx_EGR.BG` event. It does not require an external break pin or enable the break input. Break generation clears MOE, establishes `TIMx_SR.BIF`, and uses the configured BDTR idle-state and deadtime settings. AOE is disabled, so an update event does not automatically restore MOE. Phase, duty and sector writes may update timer shadow and compare registers while MOE remains cleared, but cannot restore physical outputs. Recovery is explicit initialization or an otherwise reviewed MOE-enable path. WriteFloat does not generate or clear a break fault.

## Scaling and reconstruction

With ADC volts per count `a = DRV.adc2Vlt`, physical gain per volt `g`, sensor offset in volts `v0` and physical full scale `S`, the 12-bit template computes

```text
multiplier = round(g / S × a × 32768 × 4096)
offset     = round(v0 / a)
sample_Q15 = (multiplier × (adcCount − offset)) >> 12
```

Check coefficient and result ranges before use. Storage narrows to signed 16 bits. ScaleGet reconstructs quantized parameters. Mode and sector updates copy channel coefficients into rank-specific storage. ScaleSet alone does not refresh an already copied rank.

For `twoShunt` and `twoInline`, supply exactly two of `csu`, `csv`, `csw`. SVM derives the missing current as the negative sum of the measured pair. For trap operation the generator prefers the low-side conducting phase with reversed sign, then the complementary phase with positive sign. The floating phase identifies the intended back-EMF input.

For `threeShunt`, supply all three phase currents. SVM reads all three in injected map order. Trap uses the low-side phase with reversed sign. The STM32 generator rejects `singleShunt` and `inline`.

## Conversion order and timing

The [ADC manager](../Adc.md) establishes the reference during platform startup before Mc3p computes scales or enables regular DMA requests. It configures both sequencers with the ADC disabled, then runs optional offset calibration. The initial synchronized sequence uses the SVM layout. The driver starts TIM1 only after the ranks and scales are ready. With deferOutputs set before initialization, the counter runs with main outputs disabled until the first active phase command. A software fault cancels the pending enable.

| Scan | Rank order |
|---|---|
| SVM | Bus voltage followed by the two or three configured currents in map order |
| Trap | Bus voltage, floating phase voltage, signed conducting phase current |
| Offset calibration | Only the configured currents in map order |
| Background | One to eight channels in map order |

For the U/W fixture, the six trap sectors select W, V, U, W, V, U for back EMF and +U, −W, −W, −U, −U, +W for current. Each sector refreshes both the channel and its coefficient. A return to SVM restores the current sequence.

With the 84 MHz APB2 clock and divide-by-four setting, ADC1 runs at 21 MHz. At 15 sampling cycles plus 12 conversion cycles per rank, three ranks take about 3.86 µs and four take about 5.14 µs. The 20 kHz PWM period is 50 µs. These estimates exclude trigger latency, regular scan interference and interrupt execution. Verify the sampling window, polarity and callback timing on the board. Change sectors between completed scans and the next rising trigger.

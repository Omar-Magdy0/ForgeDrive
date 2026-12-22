# MC3P on STM32

Read the [portable contract](../Mc3p.md) first. This page describes the current [STM32 template](../../../../fdlib/driver/stm32/Mc3p.c) and [configuration processing](../../../../fdlib/driver/gen/drv.py). The observations below concern generated code. Hardware behavior remains unverified.

## Resource mapping

Each entry in `mc3p.instances` combines an instance name with the following groups. The keys replace the earlier guide's separate `tim` and `adc` objects.

| Input | Interpretation |
|---|---|
| `pwm.tim`, `pwm.uh` through `pwm.wl` | Timer number and six U/V/W high/low outputs. Each output uses (active level, channel). Negative channel numbers denote complementary outputs in configuration. The template selects compare registers through the high-side channel numbers. |
| `gpio` | Signal name to (port, pin, mode, pull, speed). Match PWM and external analog names to their physical pins. |
| `analog.adc`, `analog.inj` | ADC number and synchronized signal map. Entries use (channel, sampling cycles). Include `vsbus`, phase voltages `vsu`, `vsv`, `vsw` and the measured currents. |
| `analog.bg`, `dma.bg` | Regular scan entries in conversion order and a (DMA resource, priority) pair interpreted by the [platform generator](../../../../fdlib/driver/stm32/gen/gen.py). Keep the count within the eight-entry buffer. |
| `irq.sync`, `irq.tim`, `irq.bg` | Priorities for ADC, timer update and background DMA. Check the generated vector bindings. |

For example, `"csu": (6, 15)` in the injected map selects ADC channel 6 with a requested 15-cycle sampling time. This fragment does not establish a valid pin or sampling time for a given device.

## Timing and measurement paths

- **PWM** uses a center-aligned timer and OC4 reference for TRGO. Phase duties are clamped to the cached bounds, multiplied by the auto-reload value and shifted right by 15. ReconfigurePwm refreshes the timer period, deadtime, cached bounds and compensation magnitude. It does not recompute the current threshold.
- **Synchronized scans** use a rising injected trigger. The ADC handler clears the completion flag and calls OnSyncScan. Rank 1 provides bus voltage. SVM reads phase currents from following ranks. Trap reads back EMF from rank 2 and bus current from rank 3. Match the destination to the completed conversion before changing modes.
- **Background scans** are software-started regular conversions. The intended path uses circular halfword DMA into bgData and calls OnBgScan on transfer completion. Review the DMA issue below before use. Both callbacks execute in interrupt context.
- **Offset calibration** temporarily disables injected completion interrupts and external triggering, polls software conversions and averages 2 raised to `current_sensing.calibration_samples_log2` samples (default exponent 10). It updates current offsets, restores ADC registers and requests Float. The completion wait has no timeout.

## Scaling and reconstruction

With ADC volts per count `a = DRV.adc2Vlt`, physical gain per volt `g`, sensor offset in volts `v0` and physical full scale `S`, the 12-bit template computes

```text
multiplier = round(g / S × a × 32768 × 4096)
offset     = round(v0 / a)
sample_Q15 = (multiplier × (adcCount − offset)) >> 12
```

Check coefficient and result ranges before use. Storage narrows to signed 16 bits. ScaleGet reconstructs quantized parameters. Mode and sector updates copy channel coefficients into rank-specific storage. ScaleSet alone does not refresh an already copied rank.

For `two_shunt` and `two_inline`, supply exactly two of `csu`, `csv`, `csw`. SVM derives the missing current as the negative sum of the measured pair. For trap operation the generator prefers the low-side conducting phase with reversed sign, then the complementary phase with positive sign. The floating phase identifies the intended back-EMF input.

## Implementation gaps to verify

| Observation | Consequence |
|---|---|
| The DMA memory argument casts `h->bgData[0]` to an integer, using the first sample value instead of the buffer address. | The generated destination can be invalid. Treat background DMA as unverified and resolve the address before enabling it. |
| TrapSector copies the floating phase's scale but programs rank 3 for current without selecting the corresponding rank 2 voltage channel. | Back EMF can come from a stale channel. Verify the rank mapping across all six sectors. |
| The injected trigger explicitly names TIM1 TRGO. Both mode setup paths select four ranks even when fewer are assigned. | Changing the PWM timer alone does not retarget the trigger. Inspect the full sequence and conversion time. |
| The single-shunt SVM reconstruction branch is empty. Calibration references `cs_found`, derived only for the two-sensor paths. Background DMA variables depend on a nonempty background map. | Do not infer support for every topology or an empty background list. Generate and inspect each configuration independently. |

Check [platform generation](STM32.md), actual timer and ADC routing, scale polarity, callback timing and background memory ownership before claiming target conformance.

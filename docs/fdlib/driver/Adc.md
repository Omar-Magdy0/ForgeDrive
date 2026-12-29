# ADC sampling and reference voltage

Call `FdDrv_Init(&DRV)` once before computing scales or sampling. FDGEN selects
[AdcCommon](@${fdBase}$@/fdlib/driver/AdcCommon.h) for active Adc and Mc3p
implementations. A specialized driver can select it independently.

```python
drvCfg = {
  "Adc": {"instances": [{"name": "Aux", "adc": 1, "channels": [0, 1, 2]}]},
  "AdcCommon": {"referenceMv": 2500},
}
```

## Reference sources

| `AdcCommon.source` | Configuration | Startup behavior |
| --- | --- | --- |
| `auto` (default) | Omit `referenceMv` or set it to zero for VREFINT. A positive value selects fixed mode. | Preserves existing configurations. |
| `vrefint` | Omit `referenceMv`. | STM32F4 uses the ADC1 factory calibration at 3.3 V and averages 30 samples. Host models the full scale directly. |
| `fixed` | Set `referenceMv` to the known full scale in millivolts. | Uses the configured voltage without sampling. |
| `vrefPlus` | Set `referenceMv` to the voltage wired to the dedicated VREF+ pin. | Uses the configured voltage without GPIO setup or sampling. |
| `channel` | Set `referenceMv` to the known input voltage and select `adc` and `channel`. | Measures the precision input and averages eight samples on STM32F4. |

For example, a 1.2 V reference on PA3 can use ADC1 channel 3 on STM32F401XC.

```python
drvCfg["AdcCommon"] = {"source": "channel", "referenceMv": 1200, "adc": 1, "channel": 3}
```

FDGEN derives the pin from the ADC channel and reserves it exclusively. STM32 configures the GPIO clock, analog mode and no pull before calibration. The manager borrows the converter, then disables and deinitializes it before the runtime owner starts. The reference pin must remain outside the runtime scan. Both measured modes discard the first conversion and use 480 sampling cycles. A timeout, invalid factory code, zero or saturated retained sample, or inferred full scale outside 1.7–3.6 V clears both calibration fields and invokes the platform error handler.

Dedicated VREF+ mode currently accepts STM32F401/411 V packages, STM32F446 V and Z packages, and STM32F405/407/415/417 V, Z and I packages. Verify the board wiring and package against the datasheet. Use fixed mode for a known VDDA on packages with an internal VREF+ connection.

On Host, `simulatedMv` sets the simulated full scale for measured modes (default 3300). In channel mode `inputMv` defaults to the known voltage. The simulated input is quantized to a 12-bit code before calibration. For example, setting `simulatedMv` to 3000 with a 1200 mV reference yields code 1638 and a 3.0 V full scale. Invalid simulated measurements terminate initialization.

The reference is common to the domain. STM32F4 has no separate hardware
self-calibration step here. Mc3p retains its own current offsets. Both platforms
use `DRV.adcRefVlt` in volts and `DRV.adc2Vlt = DRV.adcRefVlt / 4095` in volts
per count. `FdDrv_AdcVolts(code)` multiplies the 12-bit code by that factor.
Zero maps to zero, 2048 to 2048/4095 of the reference and 4095 to the reference
within floating-point precision. Host previously divided by 4096. Recompute
stored Host scale coefficients if they depended on the old factor. Mc3p still
uses 4096 for its binary fixed-point shift.

## Ownership

STM32F4 startup requires a blocking delay before the application tick starts.
VREFINT waits 10 µs after enabling ADC1. Channel mode waits 3 µs after enabling its converter.
Standalone Adc initialization waits 3 µs after enabling the converters.
These waits use [SystemDelayUs](STM32/STM32.md#drv) after clock setup and before the application tick starts.

Each active instance claims one ADC. FDGEN rejects duplicate claims, including
Mc3p's ADC1, and checks STM32 converter availability against CMSIS. The
STM32F401 has only ADC1. On a suitable device, use ADC3 channels 10 and 11
for an auxiliary instance alongside Mc3p. The generator assigns analog GPIOs
and checks pin conflicts. Verify package bonding and board wiring.

Channels are distinct external inputs in configured order, numbered 0–15.
ADC1 and ADC2 use PA0–7, PB0–1 and PC0–5. STM32F401/411 C packages lack
PC0–5. For a reference on PC0–5, supply a specific package code instead of
the wildcard X. ADC3 uses PA0–3, PF6–10, PF3, PC0–3 and PF4–5 in channel order.
FDGEN checks the package before assigning the PF pins. Host provides three
logical converters. An excluded implementation makes no claims.

## Sampling

Use the generated [Adc API](@${fdBase}$@/fdlib/driver/Adc.h) from one caller per
instance. A scan takes sequential software-triggered conversions. STM32 uses
480 sampling cycles per channel. Each completion poll can consume one result
and start the next conversion. Poll regularly to advance the scan.

- `Fd::Aux::Trigger()` starts a scan and invalidates previous readings. It
  rejects a busy instance or an unavailable reference.
- `Fd::Aux::Complete()` returns true only when the full scan is ready.
- `Fd::Aux::Wait(maxPolls)` performs at most that many completion checks.
  Zero only checks readiness. Exhaustion leaves the scan pending for later
  polling. The limit counts polls, with no clock or scheduler dependency.
- `Fd::Aux::Read(index, &volts)` reads by zero-based position, with
  `FdAdc_Aux_Count` entries. Failure leaves the destination untouched.
- Host `Fd::Aux::Input(index, code)` sets a 12-bit input for the next trigger.
  Inputs start at zero and the trigger snapshots all channels.

The [DVP procedure](../../Dvp/index.md) checks conversion and repeated sampling.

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

Omit `AdcCommon` or set `referenceMv` to zero for automatic reference selection.
A positive value supplies the known voltage at VREF+ in millivolts. Host uses
3300 mV by default. STM32F4 starts the shared ADC clock at APB2 divided by
four. In automatic mode it reads VREFINT on ADC1 during startup, discards the
first conversion and averages 30 samples. It calculates VREF+ from the factory
code at 3.3 V divided by the measured mean, multiplied by 3.3 V. Invalid
factory data, a zero mean or a conversion timeout clears the reference and
calls the platform error handler. ADC1 is released before sampling begins.

The reference is common to the domain. STM32F4 has no separate hardware
self-calibration step here. Mc3p retains its own current offsets. Both platforms
use `DRV.adcRefVlt` in volts and `DRV.adc2Vlt = DRV.adcRefVlt / 4095` in volts
per count. `FdDrv_AdcVolts(code)` multiplies the 12-bit code by that factor.
Zero maps to zero, 2048 to 2048/4095 of the reference and 4095 to the reference
within floating-point precision. Host previously divided by 4096. Recompute
stored Host scale coefficients if they depended on the old factor. Mc3p still
uses 4096 for its binary fixed-point shift.

## Ownership

Each active instance claims one ADC. FDGEN rejects duplicate claims, including
Mc3p's ADC1, and checks STM32 converter availability against CMSIS. The
STM32F401 has only ADC1. On a suitable device, use ADC3 channels 10 and 11
for an auxiliary instance alongside Mc3p. The generator assigns analog GPIOs
and checks pin conflicts. Verify package bonding and board wiring.

Channels are distinct external inputs in configured order, numbered 0–15.
The STM32 mapping uses PA0–7, PB0–1 and PC0–5. ADC3 currently excludes
channels 4–9 because they require a different pin map. Host provides three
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

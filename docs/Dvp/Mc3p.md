# MC3P procedures

`dvp_mc3p` uses one generated [MC3P](../fdlib/driver/Mc3p.md) instance named Bridge. Both platforms run `MC3P-MOCK` with the same [sources](@${fdBase}$@/Dvp/Mc3p/Sources.cmake) and [configuration](@${fdBase}$@/Dvp/Mc3p/config.py). The [external bridge](../fdlib/driver/Mc3p.md#external-bridge) keeps PWM, ADC, calibration and DMA inactive. Follow the [board setup](index.md#stm32f401xc) for STM32 and keep the power stage disconnected.

```sh
# Terminal 1
./Dvp/build/host/debug/bin/dvp_mc3p
# Terminal 2
python3 tools/fd.py Dvp run --host --firmware dvp_mc3p

# After separate STM32 deployment and reset
python3 tools/fd.py Dvp run --usb --firmware dvp_mc3p.elf
```

## Command checks

MC3P-MOCK exercises the [generated command path](@${fdBase}$@/Dvp/Mc3p/Commands.cpp). The [stub](@${fdBase}$@/Dvp/Mc3p/Mock.cpp) supplies the required backend hooks, tracks mode and sector, and writes initialization, sector, phase and duty calls to stderr. Protocol frames travel over Usbxch. This follows the [Host provider decision](../fdlib/driver/adr/HostMc3p.md). No motor, sensor or switching model runs.

| Command | Expected observation |
|---|---|
| Initialize at 20 kHz with full duty range and compensation off, then Trap1 at Q15 8192 | Sector 1, U duty 8192 |
| SVM with Q15 alpha 8192 and beta 0 | Sector 7, U/V/W duties 22527, 10239 and 10239 |
| Float | Mode None, with floating phase states and zero duties in the stub log |

The [tests](@${fdBase}$@/Dvp/Mc3p/test_mc3p.py) check how the verifier processes sample command feedback. On Host, for a live abort check, inspect the stub log for floating phases and zero duties. The procedure requests Float before returning from command execution, including on protocol failures.

## Scaling checks

After Float the [scaling checks](@${fdBase}$@/Dvp/Mc3p/Scale.cpp) compute, apply and read back coefficients for bus voltage and phase U current. Full scales are 60 and 50. The two 12-bit conversion conventions use 3.3/4096 and 3.3/4095 volts per count. The accepted multiplier ranges are 18022–18027 for voltage at gain 10 and 10813–10816 for current at gain 5. Expect 2047–2048 counts for the 1.65 V offset and rounded readback errors of at most 0.001 gain and 1 mV.

These checks exercise software only. The [STM32 DMA and sequencing issues](../fdlib/driver/STM32/Mc3p.md#implementation-gaps-to-verify) remain outside this procedure.

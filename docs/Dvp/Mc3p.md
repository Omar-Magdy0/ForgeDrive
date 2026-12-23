# MC3P procedures

`dvp_mc3p` uses one generated [MC3P](../fdlib/driver/Mc3p.md) instance named Bridge. The [source list](@${fdBase}$@/Dvp/Mc3p/Sources.cmake) selects different procedures for Host and STM32. Their procedure codes identify the evidence in the [report](index.md#reports).

## Host command checks

```sh
# Terminal 1
./Dvp/build/host/debug/bin/dvp_mc3p
# Terminal 2
python3 tools/fd.py Dvp run --host --firmware dvp_mc3p
```

MC3P-MOCK exercises the [generated command path](@${fdBase}$@/Dvp/Mc3p/Commands.cpp). The [stub](@${fdBase}$@/Dvp/Mc3p/Mock.cpp) supplies the required backend hooks, tracks mode and sector, and writes initialization, sector, phase and duty calls to stderr. Protocol frames travel over Usbxch. This follows the [Host provider decision](../fdlib/driver/adr/HostMc3p.md). No motor, sensor or switching model runs.

| Command | Expected observation |
|---|---|
| Initialize at 20 kHz with full duty range and compensation off, then Trap1 at Q15 8192 | Sector 1, U duty 8192 |
| SVM with Q15 alpha 8192 and beta 0 | Sector 7, U/V/W duties 22527, 10239 and 10239 |
| Float | Mode None, with floating phase states and zero duties in the stub log |

The [tests](@${fdBase}$@/Dvp/Mc3p/test_mc3p.py) check how the verifier processes sample command feedback. For a live abort check, inspect the stub log for floating phases and zero duties. The procedure requests Float before returning from command execution, including on protocol failures.

## STM32F401xC scaling checks

Follow the [board setup](index.md#stm32f401xc) and keep the power stage physically disconnected or independently disabled.

```sh
python3 tools/fd.py Dvp run --usb --firmware dvp_mc3p.elf
```

MC3P-SCALE calls [ScaleCompute, ScaleSet and ScaleGet](@${fdBase}$@/Dvp/Mc3p/Scale.cpp) after platform initialization. The [configuration](@${fdBase}$@/Dvp/Mc3p/config.py) sets voltage and current full scales to 60 and 50. With the generated 3.3/4095 volts per count and 1.65 V offset, expect a bus voltage multiplier of 18027 for gain 10 and a phase U current multiplier of 10816 for gain 5. Accept 2047–2048 offset counts and rounded absolute readback errors up to one thousandth of gain and 1 mV.

The generated platform reserves TIM1, ADC1 and DMA2 stream 0 and configures PA8–10 and PB13–15 as inputs. The procedure never calls bridge Init or starts PWM, conversion, calibration or DMA. The two background entries satisfy template generation only. See the [DMA destination and sequencing gaps](../fdlib/driver/STM32/Mc3p.md#implementation-gaps-to-verify) before considering active tests. This procedure verifies software scaling only.

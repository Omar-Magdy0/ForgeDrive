# Configuration

[FdDrvCfg.py](@${fdBase}$@/ForgeDriveMC/FdDrvCfg.py) selects driver resources, scaling and position source. [Code generation](CodeGeneration.md) binds the selected configuration into the build. [Sys.cpp](@${fdBase}$@/ForgeDriveMC/PmsmControl/Sys.cpp) supplies application limits and startup requests. [RPC](Api.md) changes live state. Initialization reapplies the defaults.

## Board resources

The board file assigns peripheral instances, channels and pins. The table describes their roles in the current configuration.

| Resource | STM32 configuration |
| --- | --- |
| MC3P timer | Complementary PWM pairs for U, V and W. A dedicated compare channel triggers the MC3P ADC. |
| MC3P ADC | 12-bit conversion with 50 A and 60 V scales. The injected scan samples bus voltage and two inline phase currents. The regular scan uses DMA for temperature and potentiometer readings. |
| XMC timer | Independent periodic trigger for mechanical control. |
| Position | Hall capture timer by default. Encoder uses a quadrature counter and index input. OpenLoop omits sensor resources. |
| Communication | USB exchange with VID 0xFFFF and PID 0x0001. TX 2048 bytes and RX 512 bytes. |

Host defaults to Model feedback. The [position guide](PosDriver.md) covers source selection. The [simulation](Sil.md) has separate plant parameters.

## Runtime settings

| Group | Startup request | Interpretation |
| --- | --- | --- |
| PWM | 20000 Hz, 600 ns, duty 0 to 0.95, maxModIdx 1 | Rate range 5000–40000 Hz and dead time 300–1000 ns. Duty is a fraction. |
| Compensation | dtcActive false, dtcThresh 0 A | Optional polarity-dependent duty correction. The threshold uses the current scale. |
| Analog | Gain and offset 1 for all inputs, offsetCalib true | Offset in ADC input volts. Gain converts corrected sensor voltage to physical units. |
| Model | 0.1 Ω, 1 mH on both axes, 1 Wb, 0.1 kg·m², 0.1 N·m·s/rad | Pole pairs come from the selected source. Torque conversion uses flux and pole pairs. |
| CD and CQ | 0.1, 0.01, 0 | Gains in kp, ki, kd order |
| Position | 0.1, 0.00001, 0.00001 | Every tenth XMC update |
| Speed | 0.1, 0.5, 0 | Every eligible XMC update |
| Scomm | 2.5 V DC, 2 V injection, 20 scans per cycle, 10000 settle scans, 20000 requested cycles | See [effective sampling](Scomm.md#sampling-window). |

The [analog scale helper](@${fdBase}$@/fdlib/driver/Mc3p.h) rounds offset to ADC counts and gain to a signed integer coefficient. The STM32 scan subtracts the offset, multiplies by that coefficient and shifts by 12. Startup calibration averages 1024 current samples. Changing offsetCalib sets a flag for initialization. Check the active rank mapping and calibration before interpreting a live update. Host converts simulated physical quantities directly.

The [PWM setter](@${fdBase}$@/ForgeDriveMC/PmsmControl/PmsmControlApi.cpp) checks minDuty in [0, 1] and requires maxDuty at least minDuty. It has no separate upper bound check for maxDuty or range check for maxModIdx. The analog setter does not check coefficient representability. The model setter checks pole-pair acceptance but does not validate all physical coefficients. Read back quantized settings and inspect [protection thresholds](Protection.md) separately.

# Protection and recovery

The application has separate paths for feedback loss, control saturation, software faults and emergency shutdown. The [startup limits](@${fdBase}$@/ForgeDriveMC/PmsmControl/Sys.cpp) come from ConfigGen. The motor RPC service has no setter for these limits.

```mermaid
flowchart TD
  A[Active scan] --> B{Ready feedback}
  B -->|No| C[Idle]
  B -->|Yes| D{Angle available}
  D -->|Yes| E[Transform currents and check limits]
  E --> G{Fault mask}
  G -->|Zero| H[Regulate or inject, then SVM]
  G -->|Nonzero| F[WriteFloat]
  C --> F
  D -->|No| F
```

## Scan checks

[FOC](@${fdBase}$@/ForgeDriveMC/PmsmControl/PmsmControlFoc.cpp) performs these checks for both current control and Scomm voltage injection. All comparisons are strict. A failed bus voltage check skips the bus current calculation. The phase magnitude check still runs.

| Condition | Action | Recovery |
| --- | --- | --- |
| Required feedback missing | XMC skips control. PWM enters Idle and floats. | Restore readiness and request an active mode. |
| Angle lookup fails after readiness check | Float without setting a fault bit. | Retry on the next eligible scan. |
| Bus below 30 V or above 40 V | Latch Uvlo or Ovlo. | Correct the condition and clear the mask. |
| Absolute estimated bus current above 60 A | Latch Overcurrent. | Correct the condition and clear the mask. |
| Estimated phase-vector magnitude above 60 A | Latch Overcurrent. | Check measurement range before relying on this threshold. |
| Commissioning task table full | Set TaskStack during mode entry. | Inspect mode and task state before clearing. |

Power uses the previous voltage command and present current, approximately 1.5 × (id vd + iq vq). Bus current divides this estimate by measured voltage. The [controller constructor](@${fdBase}$@/ForgeDriveMC/PmsmControl/PmsmControl.cpp) converts the current thresholds to unsigned Q15. With the 50 A base, 60 A corresponds to about 39321 counts. The [magnitude approximation](Foc.md#voltage-and-modulation) takes two signed 16-bit inputs. At both rails the upper estimate is about 45800 counts. A single axis at full scale stays below the trip threshold. The estimate cannot establish a physical phase-current bound beyond the sensor range.

The 20 A reference limit constrains FOC commands. Voltage limiting and duty clamping constrain modulation. These controls do not latch faults. Scomm bypasses current regulation. Overload, CurrentSense and Overtemp are declared bits without detection in these paths. The background callback does not consume temperature. The application fault callback is empty.

A nonzero mask floats the bridge without changing the active mode. ClearFault clears every bit without resetting references or PID history. An eligible scan can resume immediately. The next measurement can relatch a fault. Early returns leave some telemetry stale. See [commissioning interruption](Scomm.md#completion-and-limitations).

## Emergency paths

The [STM32 driver](@${fdBase}$@/fdlib/driver/stm32/Mc3p.c) configures the external timer break input disabled. A configured interrupt priority alone does not establish hardware overcurrent protection. EmergencyShutdown generates a software break event. Sys invokes it at startup and from FdDrv_OnFatalFault. The [fatal handler](@${fdBase}$@/fdlib/driver/stm32/System.c) invokes the application hook independently of the motor fault mask.

A retained crash blocks [initialization](Execution.md#startup-gate). Clear the retained record through the device service and check status. Recovery initializes idle with outputs deferred. ClearFault only affects the motor mask. The FreeRTOS stack overflow hook disables interrupts and loops without an explicit bridge shutdown in that hook.

The [Host provider](@${fdBase}$@/ForgeDriveMC/platform/host/Mc3p.cpp) latches its own fault flag and zeros drives and duties on emergency shutdown. Hardware initialization clears this flag. The simulated response cannot establish physical shutdown latency or external protection coverage.

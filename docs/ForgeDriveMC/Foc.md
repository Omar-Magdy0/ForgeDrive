# Field-oriented control

[Mode dispatch](@${fdBase}$@/ForgeDriveMC/PmsmControl/PmsmControl.cpp) updates position in every mode. Active operation requires ready feedback. Torque requires electrical alignment. Speed also requires measured, ready velocity. Position adds a mechanical reference. See [source-specific readiness](PosDriver.md) and [control numerics](../ControlNumerics.md).

## Reference generation

```mermaid
flowchart LR
  P[Position error] --> PP[Position PID]
  PP --> S[Speed reference]
  S --> SP[Speed PID]
  SP --> Q[Torque current]
  Q --> L[Current limit]
  L --> D[d and q references]
  D --> PI[Current PIDs]
  I[Phase currents] --> C[Clarke and Park]
  C --> PI
  A[Electrical angle] --> C
  PI --> V[Voltage limit]
  V --> R[Inverse Park]
  A --> R
  R --> M[Bus normalization and SVM]
```

[FOC entry](@${fdBase}$@/ForgeDriveMC/PmsmControl/PmsmControlFoc.cpp) resets four PIDs and selects current control. At startup XMC runs at 4 kHz. The position divider of ten gives 400 Hz. Position error uses signed multi-turn Q31 turns. The controller clips it to ±1/3600 turn before stepping the PID and accumulating a saturated speed reference.

Speed mode starts at the speed reference. Position and speed both use the speed error shifted right two bits. The speed PID output shifted right 16 bits increments the saturated Q15 torque-current reference. Torque mode bypasses both outer loops. Bypassed controllers receive zero error when stepped.

The [controller](@${fdBase}$@/ForgeDriveMC/PmsmControl/PmsmControl.h) uses Kt = polePairs × flux_wb. Torque divided by Kt gives q current before normalization by the current scale. Zero Kt gives zero inverse gain. The normal d reference is zero. The MTPA branch is unfinished and leaves both references zero. XMC scales the pair to the configured current limit using the approximate MaxaMinb magnitude and publishes it under a guard.

## PWM and protection

The synchronized scan reads U and V currents. Clarke and Park use the current electrical angle to obtain d and q. Power uses the previous voltage command and the new currents, approximately 1.5 × (id vd + iq vq). Bus current is estimated from power divided by bus voltage.

| Condition | Response |
| --- | --- |
| Feedback fails the active mode gate | XMC skips regulation. PWM selects Idle and floats the bridge. |
| Electrical angle lookup fails inside FOC | Float immediately before current transforms. |
| Bus above maximum or below minimum | Latch Ovlo or Uvlo and skip bus-current division. |
| Absolute estimated bus current or phase-vector magnitude exceeds its trip limit | Latch Overcurrent. |
| Any fault bit remains set | Float before calculating the next voltage command. |

The checks use strict inequalities. Phase magnitude is checked even on a bus voltage fault. A latched fault can coexist with an active mode. Clearing the mask allows the next eligible scan to drive again. Overload, CurrentSense and Overtemp appear in the schema without corresponding checks in this loop. The application fault callback is empty. Early returns can leave telemetry from earlier scans.

Current errors drive incremental voltage PIDs. [Commissioning](Scomm.md) instead supplies voltage references directly. Both paths limit the voltage vector using bus voltage times the modulation factor. That factor includes the duty span, compensation allowance and requested modulation index divided by √3. Inverse Park rotates the result back to stationary axes. Division by bus voltage precedes MC3P space-vector modulation.

For a trace, compare the [PWM tuple](index.md#ownership-and-concurrency) with the fault mask and mode. Check the first scan after feedback loss separately from a voltage trip. See the [timing decision](adr/ControlTiming.md).

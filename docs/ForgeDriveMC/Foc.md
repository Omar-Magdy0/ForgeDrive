# Field-oriented control

[Mode dispatch](@${fdBase}$@/ForgeDriveMC/PmsmControl/PmsmControl.cpp) updates position in every mode. Active operation requires ready feedback. Torque requires electrical alignment. Speed also requires measured, ready velocity. Position adds a mechanical reference. See [source-specific readiness](PosDriver.md) and [control numerics](../ControlNumerics.md).

## Operating states

```mermaid
stateDiagram-v2
  [*] --> Idle
  Idle --> Foc: Ready mode request or startup attempt
  Idle --> Scomm: Ready commissioning request
  Foc --> Idle: Idle request or PWM feedback loss
  Scomm --> Idle: Idle request or PWM feedback loss
  Foc --> Foc: Eligible setpoint changes mechanical mode
  Scomm --> Scomm: Identification finishes
```

The [startup sequence](Execution.md) can enter Foc directly. A request to enter an active mode while already active fails. SetSetpoint can select a new mechanical mode without resetting PIDs. A mode request alone does not clear old references. Idle floats on the next scan. There is no automatic alignment, acceleration ramp or feedback switchover. OpenLoop integrates an application velocity command and supplies electrical phase for torque mode. The inner current loop still runs. The [position source](PosDriver.md) determines which feedback guarantees are available.

## Reference generation

The diagram shows the position cascade. For speed, supply the speed reference directly. For torque, supply the torque-current reference directly. The protection gate permits a voltage update only when the mask is clear.

```mermaid
flowchart TD
  subgraph XMC
    P[Position PID] --> S[Speed PID]
    S --> Q[Limit q reference, d zero]
  end
  subgraph PWM
    Q --> PI[Current PIDs]
    I[Clarke and Park] --> PI
    I --> G[Protection gate]
    G --> PI
    PI --> V[Limit voltage and inverse Park]
    V --> M[Normalize by bus and apply SVM]
  end
  M --> B[Bridge and motor]
  B -->|U and V currents| I
  B --> A[Position source]
  A -->|Position| P
  A -->|Speed| S
  A -->|Electrical angle| I
  A --> V
```

[FOC entry](@${fdBase}$@/ForgeDriveMC/PmsmControl/PmsmControlFoc.cpp) resets four PIDs and selects current control. At startup XMC runs at 4 kHz. The position divider of ten gives 400 Hz. Position error uses signed multi-turn Q31 turns. The controller clips it to ±1/3600 turn before stepping the PID and accumulating a saturated speed reference.

Speed mode starts at the speed reference. Position and speed both use the speed error shifted right two bits. The speed PID output shifted right 16 bits increments the saturated Q15 torque-current reference. Torque mode bypasses both outer loops. Bypassed controllers receive zero error when stepped.

The [controller](@${fdBase}$@/ForgeDriveMC/PmsmControl/PmsmControl.h) uses Kt = polePairs × flux_wb. Torque divided by Kt gives q current before normalization by the current scale. Zero Kt gives zero inverse gain. The normal d reference is zero. The MTPA branch is unfinished and leaves both references zero. XMC scales the pair to the configured current limit using the approximate MaxaMinb magnitude and publishes it under a guard.

## Acquisition and frames

The [board](Configuration.md) measures bus voltage, W and U. In an SVM sector the STM32 driver reconstructs V = −U − W assuming zero net phase current. Host supplies all three currents directly. ReadSync branches on the previous sector. In Float the STM32 provider updates the bus field alone and Host also updates only the bus field. The first active calculation can therefore use retained values. Check sector history when investigating startup or repeated float commands.

Current and voltage are signed Q15 fractions of 50 A and 60 V. Bus voltage is unsigned with the same denominator. Mechanical position uses signed 64-bit Q31 turns and speed uses signed 32-bit Q15 turns per second. Electrical phase wraps at 32768 counts per turn. The [numerics reference](../ControlNumerics.md) covers conversion and quantization.

The [fixed-point transforms](@${fdBase}$@/fdlib/math/control.h) use the following signs. With c = cos θe and s = sin θe, the stationary α axis follows U. At zero electrical angle d follows α and q follows β.

```text
iα = iU                     iβ = (iU + 2 iV) / √3
id = iα c + iβ s            iq = iβ c − iα s
vα = vd c − vq s            vβ = vd s + vq c
```

Products accumulate before the right shift by 15 and signed saturation. A positive α input at a quarter turn gives negative q. The incremental PIDs apply the following change to each stored reference or voltage.

```text
Δu[n] = (kp + ki + kd) e[n] − (kp + 2 kd) e[n−1] + kd e[n−2]
```

Gain coefficients use Q31 for mechanical loops and Q15 for current loops. The step carries the fractional remainder forward. Gains operate per update. Changing the update rate changes the effective dynamics. FOC entry resets PID history, but the stored d/q voltages are separate state.

## Voltage and modulation

Current errors drive incremental voltage PIDs. [Commissioning](Scomm.md) instead supplies voltage references directly. Both paths limit the voltage vector using bus voltage times the modulation factor. That factor includes the duty span, compensation allowance and requested modulation index divided by √3. Inverse Park rotates the result back to stationary axes. Division by bus voltage precedes MC3P space-vector modulation.

For a trace, compare the [PWM tuple](Daq.md#ownership-and-concurrency) with the fault mask and mode. Check the first scan after feedback loss separately from a voltage trip. See the [timing decision](adr/ControlTiming.md).

For a vector with larger absolute component a and smaller b, the magnitude approximation takes the larger of 127a/128 + 3b/16 and 27a/32 + 71b/128 before coefficient quantization. Both current and voltage limits scale the two axes together. The [protection gate](Protection.md) runs before the voltage update.

[WriteSvm](@${fdBase}$@/fdlib/driver/Mc3p.h) takes α and β divided by bus voltage. It forms the phase values α, −α/2 + √3β/2 and −α/2 − √3β/2. Their nonnegative sign bits select the sector. After optional dead-time correction the driver subtracts the midpoint of the largest and smallest phase values and adds the midpoint of the duty bounds. The STM32 provider clamps each duty and writes the timer compare as duty times reload. Host applies the bounded duty to the [averaged inverter](Sil.md).

An all-zero vector produces sign code 111 and selects the Float sector in the switch. The STM32 sector update for this case does not explicitly write floating phase states. Distinguish this path from WriteFloat when tracing zero commands.

# Self-commissioning

[Commissioning](@${fdBase}$@/ForgeDriveMC/PmsmControl/PmsmControlScomm.cpp) identifies winding resistance and two axis inductances. Enter Scomm from Idle with [eligible feedback](Foc.md). Entry resets FOC, selects voltage mode and registers a task in the four-slot controller table. XMC still updates feedback but its commissioning handler is empty. See the [voltage path decision](adr/Commissioning.md).

## Measurement sequence

```mermaid
flowchart TD
  E[Enter Scomm] --> R[Constant d voltage]
  R --> A[Settle and sample]
  A --> B[Compute resistance]
  B --> D[DC bias and d sinusoid]
  D --> C[Settle and sample]
  C --> L[Compute d inductance]
  L --> Q[DC bias and q sinusoid]
  Q --> F[Settle and sample]
  F --> G[Compute q inductance]
  G --> H[Remove task]
```

The control task sets the excitation, resets accumulators and records the PWM tick. After minSettleTicks it publishes N = sampleCycles × hfiN samples. PWM applies the voltage through FOC, multiplies the selected current by the previous scan's sine and cosine, accumulates both products and releases the decremented count. The task waits for zero before reading the sums.

The first stage fixes phase at π/2 with zero phase increment. Resistance is commanded DC plus injection voltage divided by average d current. The next stages use a quantized phase increment of 1/hfiN turns per scan. With angular frequency Ω calculated from that increment and PWM rate, the two demodulated currents Is and Ic are twice the normalized mean products. The series RL estimate is L = √(V²/(Is² + Ic²) − R²)/Ω. V is the requested injection amplitude. Clipping, rotor motion and insufficient settling can bias the estimate.

## Completion and limitations

The result stays in commissioning state. [GetModel](Api.md) reads the configured model. The service exposes neither result retrieval nor progress. The last stage removes the task while the mode and q injection remain active. Idle floats the bridge on the next scan. The exit hook does not cancel a pending task. A full task table sets TaskStack and attempts to select Idle, but the outer mode setter subsequently writes the requested mode.

The voltage path reads live electrical angle even though injection setup zeros the stored angle. The sampling counter can advance after an early FOC return using stale current. Zero sample cycles are accepted. The estimator lacks explicit guards for zero current, zero frequency and negative square-root arguments. Check these cases and interrupted commissioning in [SIL](Sil.md) before interpreting results.

## Proposed profiling work

The [model schema](@${fdBase}$@/ForgeDriveMC/Fdmc/Fdmc.proto) already carries flux linkage, inertia, viscous friction and pole pairs. The following are candidate experiments with no committed delivery date.

- Estimate flux linkage from back EMF versus electrical speed under known current conditions. Establish voltage scaling, phase convention and inverter loss correction first.
- Fit inertia and viscous friction from torque, speed and acceleration across multiple operating points. Separate load torque and combined inertia from motor-only coefficients.
- Profile resistance against temperature and inductance against bias current. Define the operating point, uncertainty and interpolation before consuming a profile.
- Compare estimates against known plant parameters and reject invalid windows. Define cancellation, output shutdown, result publication and explicit model acceptance before adding automatic tuning.

# Self-commissioning

[Commissioning](@${fdBase}$@/ForgeDriveMC/PmsmControl/PmsmControlScomm.cpp) identifies winding resistance and two axis inductances. Enter Scomm from Idle with [eligible feedback](Foc.md). Entry resets FOC, selects voltage mode and registers a task in the four-slot controller table. XMC still updates feedback but its commissioning handler is empty. See the [voltage path decision](adr/Commissioning.md).

## Measurement sequence

```mermaid
flowchart TD
  E[Enter Scomm] --> R[Constant d voltage]
  R --> A[Settle, sample and compute resistance]
  A --> D[DC bias and d sinusoid]
  D --> L[Settle, sample and compute d inductance]
  L --> Q[DC bias and q sinusoid]
  Q --> G[Settle, sample and compute q inductance]
  G --> H[Remove task]
```

## Sampling window

The [configuration](Configuration.md) defaults to 20 scans per period, 10000 settling scans and 20000 requested cycles. The setter caps the cycle count at floor(65535 / hfiN). At startup that gives 3276 cycles and 65520 samples per stage. At 20 kHz the nominal excitation is 1 kHz, settling takes 0.5 s and sampling takes 3.276 s. The three stages take at least 11.328 s plus task scheduling and transition delays. Zero hfiN selects ten. The setter bounds the injection amplitude and reserves room for it in the signed DC command.

The control task sets the excitation, resets accumulators and records the PWM tick. After minSettleTicks it publishes N = sampleCycles × hfiN samples. PWM applies the voltage through FOC, multiplies the selected current by the previous scan's sine and cosine, accumulates both products and releases the decremented count. The task waits for zero before reading the sums.

The task polls at 5 ms intervals. A stage transition can wait for a later visit even after the last sample. The phase advances during settling. Each window uses a rectangular average over the requested cycles. There is no convergence test, adaptive termination or additional filtering in the estimator. The sine and cosine accumulators are signed 64-bit sums of Q30 products.

```mermaid
sequenceDiagram
  participant C as ctrl task
  participant P as PWM
  participant F as FOC voltage path
  C->>P: Configure excitation and reset sums
  P->>F: Apply injection during settling
  C->>P: Publish sample count
  loop Each remaining scan
    P->>F: Apply voltage and read current
    P->>P: Accumulate and decrement
  end
  P->>C: Zero count releases sums
  C->>C: Estimate and advance stage
```

The first stage fixes phase at π/2 with zero phase increment. Resistance is commanded DC plus injection voltage divided by average d current. ## Heterodyning for Ld and Lq

The two inductance stages use the same estimator. For Ld, add the sinusoid to the d-axis DC bias and measure d current. For Lq, keep the d bias, inject the sinusoid on q and measure q current. In both cases V is the requested sinusoidal peak voltage in volts, excluding the bias.

The [PWM loop and estimator](@${fdBase}$@/ForgeDriveMC/PmsmControl/PmsmControlScomm.cpp) use the current sample i[n] and the **previous scan's injection phase** φ[n−1]. The phase for the new voltage command is φ[n]. This distinction matters when comparing the measured phase lag with a trace.

```mermaid
flowchart TD
  I["Axis current i[n] in A"] --> S["i[n] × sin φ[n−1]"]
  I --> C["i[n] × cos φ[n−1]"]
  S --> A["Is = 2 × mean over N scans"]
  C --> B["Ic = 2 × mean over N scans"]
  A --> M["Peak current I = √(Is² + Ic²)"]
  B --> M
  M --> Z["Impedance magnitude Z = V / I"]
  Z --> L["Ld or Lq = √(Z² − R²) / Ω"]
  R["DC resistance R"] --> L
  W["Injection frequency Ω in rad/s"] --> L
```

Multiplying by a reference at the injection frequency shifts the matching current component to DC and produces a second term at twice the frequency. For an ideal response i = I sin(φ − δ), with φ the reference phase and δ the lag, the sine product is I[cos δ − cos(2φ − δ)]/2. Averaging over whole cycles removes the oscillating term. Doubling the means gives Is = I cos δ and Ic = −I sin δ. Combining both recovers the peak amplitude even when the response lags the reference. See [Principles of Lock-in Detection](https://www.zhinst.com/others/en/resources/principles-of-lock-in-detection/) from Zurich Instruments for the mixer and quadrature explanation.

In firmware the products are Q30 counts. The task multiplies each sum by 2 × 50 A / (N × 2³⁰) for the current board. It computes Ω = 2π × PWM frequency × quantized turns per scan, where the phase increment is Q15(1/hfiN). Quantization can leave a small residual after averaging. The series RL assumption gives Z² = R² + (ΩL)², so the final step removes the resistive contribution and returns henries. Clipping, rotor motion and insufficient settling can bias the estimate.

## Completion and limitations

The result stays in commissioning state. [GetModel](Api.md) reads the configured model. The service exposes neither result retrieval nor progress. The last stage removes the task while the mode and q injection remain active. Idle floats the bridge on the next scan. The exit hook does not cancel a pending task. A full task table sets TaskStack and attempts to select Idle, but the outer mode setter subsequently writes the requested mode.

The voltage path reads live electrical angle even though injection setup zeros the stored angle. The sampling counter can advance after an early FOC return using stale current. Zero sample cycles are accepted. The estimator lacks explicit guards for zero current, zero frequency and negative square-root arguments. Check these cases and interrupted commissioning in [SIL](Sil.md) before interpreting results.

## Proposed profiling work

The [model schema](@${fdBase}$@/ForgeDriveMC/Fdmc/Fdmc.proto) already carries flux linkage, inertia, viscous friction and pole pairs. The following are candidate experiments with no committed delivery date.

- Estimate flux linkage from back EMF versus electrical speed under known current conditions. Establish voltage scaling, phase convention and inverter loss correction first.
- Fit inertia and viscous friction from torque, speed and acceleration across multiple operating points. Separate load torque and combined inertia from motor-only coefficients.
- Profile resistance against temperature and inductance against bias current. Define the operating point, uncertainty and interpolation before consuming a profile.
- Compare estimates against known plant parameters and reject invalid windows. Define cancellation, output shutdown, result publication and explicit model acceptance before adding automatic tuning.

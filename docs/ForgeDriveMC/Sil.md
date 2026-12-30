# Software in the loop

The Host preset runs the application scheduler and generated driver interfaces against a virtual inverter and motor. Read the [runtime overview](index.md) for tick synchronization and the [position bindings](PosDriver.md) for sensor selection.

## Build and launch

From the repository root, build the default Host Debug preset and launch the window with a working display and OpenGL context.

```sh
python3 tools/fd.py ForgeDriveMC build --device host -j 1
ForgeDriveMC/build/host/debug/ForgeDriveMC
```

The [Host server](@${fdBase}$@/fdlib/driver/host/SilServer.h) exposes USB exchange on loopback port 5001. Connect ForgeTool via TCP to 127.0.0.1 and inspect the [control API](Api.md). The window is part of the normal executable. Headless scope and recording tests exercise the model and visualization logic separately. ForgeTool headless mode runs the client service.

```mermaid
flowchart LR
  subgraph Shared firmware
    C[PmsmControl] --> M[MC3P interface]
    C --> D[RPC and DAQ]
  end
  subgraph Host
    M --> I[Duty and drive state]
    I --> P[Motor step]
    P --> S[Simulated sensors]
    S --> C
    P --> R[Scope and recording]
    R --> G[Dashboard]
  end
  D <--> T[ForgeTool over TCP]
```

## Simulation step

```mermaid
sequenceDiagram
  participant T as SilTick
  participant M as Host MC3P
  participant C as PWM callback
  participant P as Motor model
  T->>M: Scheduled scan
  M->>M: Update position or simulated sensor
  M->>C: OnSyncScan
  C->>M: Phase command and PWM telemetry
  M->>P: Advance with inverter input
  P->>M: New state
  M->>M: Capture scope row
  M->>T: Schedule next scan
```

[MC3P](@${fdBase}$@/ForgeDriveMC/platform/host/Mc3p.cpp) schedules a relative delay of 10⁹ divided by the configured PWM frequency in nanoseconds. The controller sees the state before integration. The scope sees the state afterward. Compare these streams by simulation time and account for this ordering. [SilTick](@${fdBase}$@/fdlib/driver/host/SilTick.h) also schedules peripheral events. Hall and encoder simulation exercise the selected event path while Model reads rotor state directly.

The internal SilTick worker advances in 1 ms wall-clock batches. It dispatches events in timestamp order with registration order breaking ties. Callbacks can schedule more events within the same batch. The [Host port](@${fdBase}$@/ForgeDriveMC/platform/host/port.cpp) coordinates the scheduler tick with idle completion. CPU load can delay wall-clock progress. The plant clock adds the configured floating-point step each scan, while event delays use integer nanoseconds. Rate changes update the step and subsequent scheduling. An already queued event retains its deadline.

## Inverter and feedback

The Host provider clamps duties and maps complementary drive to the requested fraction, high to one and low to zero. Float clears the drive flag. For a driven phase the equivalent source voltage is duty × Vbus plus a dead-time correction. Above 0.05 A the correction subtracts Vbus × dead time in seconds × PWM frequency. Below −0.05 A it adds the same amount. The dead band has zero correction.

For a floating phase with current above 0.2 A the source is −0.7 V. Below −0.2 A it is Vbus + 0.7 V. Both use on resistance. Otherwise the source is half bus voltage with off resistance. Terminal voltage subtracts the current times that resistance. This is an averaged model with diode approximations. It does not resolve individual switching edges, ADC conversion delays or sensor noise.

ReadSync converts bus and phase currents directly to the configured fixed-point scales in SVM. The floating path supplies bus voltage alone. Analog calibration is a stub. The selected position provider samples the rotor or synthesizes sensor events. See [position feedback](PosDriver.md).

## Plant equations

The [plant](@${fdBase}$@/ForgeDriveMC/platform/host/sil.h) uses double precision. With pole pairs p, mechanical angle θ and speed ω, electrical angle is pθ plus rotor offset and electrical speed is pω. Phase flux is permanent magnet flux ψ plus L times phase current i. The voltage balance includes winding and inverter resistance, back EMF, the speed-dependent inductance derivative and the current derivative.

For phase angles φ = θe, θe − 2π/3 and θe + 2π/3 the default magnet derivative is −λ sin φ. The self inductance is Ls + Lm cos(2φ). Mutual terms for AB, BC and CA are −Ms − Lm cos(2φ + π/3) in the same order. With source vector u, neutral voltage vn, diagonal resistance R including inverter resistance and primes denoting electrical-angle derivatives, the phase equation is

```text
u − vn · 1 = R i + ωe (ψ′ + L′ i) + L di/dt
```

The electrical solver uses backward Euler and eliminates the third phase current using the zero-sum constraint. Subtracting the third phase equation from the first two removes neutral voltage. The solver inverts the resulting two-by-two system and reconstructs neutral voltage afterward. A drive-state change selects 20 electrical substeps for ten base steps by default. Rotor coefficients stay fixed across substeps. The 400 Hz filter updates terminal and neutral voltages once per base step using gain 2π × cutoff × step. Developed torque combines magnet alignment and reluctance contributions, p times the sum of iᵀψ′ and ½iᵀL′i, with derivatives taken against electrical angle.

For combined motor and load inertia J and viscous damping B, the mechanical update is ω′ = (T − Tload + Jω/Δt)/(J/Δt + B), followed by θ′ = θ + Δtω′. Compare model torque with the controller's [current-based estimate](Foc.md). The plant has its own parameters and includes reluctance torque.

## Default plant

| Quantity | Host initialization |
| --- | --- |
| Supply and inverter | 36 V, 0.008 Ω on, 1 MΩ off |
| Motor | Rs 0.25 Ω, Ls 0.8 mH, Lm 0.2 mH, Ms = Ls/3 |
| Rotor | Flux linkage 0.025 Wb, zero offset, inertia 0.00008 kg·m², damping 0.01 N·m·s/rad |
| Load | Inertia 0.001 kg·m², torque (0.000012 ω + 0.05) ω |
| Timing | Step = reciprocal PWM rate. Dead time comes from PWM configuration. |

The provider copies pole pairs from the controller at initialization. The dummy load contributes torque separately from the plant damping terms. The controller's startup flux is 1 Wb. SetModel updates controller state without replacing plant coefficients. Compare controller and plant values explicitly when testing identification. The source includes a trapezoidal flux derivative but initialization selects the sinusoidal function.

## Dependencies

The [host build](@${fdBase}$@/ForgeDriveMC/platform/host/platform.cmake) uses Threads, FreeRTOS, OpenGL, GLFW, ImGui, ImPlot and rtplot. HDF5 is optional. The [launcher](@${fdBase}$@/ForgeDriveMC/platform/host/platform.cpp) runs the scheduler on a worker and joins it during shutdown. See the [host MC3P decision](../fdlib/driver/adr/HostMc3p.md) for ownership.

## SIL visualization

The [host MC3P provider](@${fdBase}$@/ForgeDriveMC/platform/host/Mc3p.cpp) captures one row after each motor step. [SilScope](@${fdBase}$@/ForgeDriveMC/platform/host/SilScope.cpp) rounds simulation seconds to microseconds and supplies all 27 signals to a shared [rtplot group](../middleware/utils/RtPlot.md). Trigger time advances only with new simulation timestamps. A separate publisher runs approximately every 16 ms of host time. The main thread draws the [dashboard](@${fdBase}$@/ForgeDriveMC/platform/host/SilGui.cpp) from published frames. Pause holds the waveform while simulation, acquisition and the 1,000-step dashboard summary continue.

The initial view shows phase currents, line-to-neutral voltages and torque. Use Signals to select ground, line-to-line, filtered neutral, EMF, alpha/beta or d/q traces. Auto starts on rising Ia at 2 A with 1 A hysteresis and a 10 ms pre-trigger plus 40 ms post-trigger window. A clock rewind or step-size change clears history and pending captures. The next GUI pass clears the old display and restores the live anchor. Use [Layout](../middleware/utils/RtPlotImGui.md#layout-and-persistence) to organize and save plots.

For the host Debug regression check, build the host application, then run `cmake --build ForgeDriveMC/build/host/debug -j 1 --target SilScopeTests` and `ForgeDriveMC/build/host/debug/SilScopeTests`. The test steps the real motor model with controlled inputs and uses headless ImGui and ImPlot contexts.

## SIL recording

The SIL dashboard uses the [rtplot recording controls](../middleware/utils/RtPlotImGui.md#optional-hdf5-recording). Host builds discover HDF5 C++ by default. Set `FD_SIL_HDF=OFF` to disable recording. The motor model and scope tests build without HDF5.

The dashboard now records the 27 selectable SIL scope signals. The former motor-state and parameter snapshot files are replaced by `/groups/shared` with one time axis. The values are the float64 rows supplied by SilScope, and `time_ns` is simulation time rounded to microseconds and expressed in nanoseconds. A clock rewind remains visible in the continuous file. Scope reset clears the displayed capture while recording continues.

For headless verification with Python, NumPy and h5py, run these commands from the repository root.

```sh
cmake --build ForgeDriveMC/build/host/debug -j 1 --target SilRecordingTests
python3 ForgeDriveMC/platform/host/test_SilRecording.py ForgeDriveMC/build/host/debug/SilRecordingTests
```

The test compares raw model values with continuous recordings and a paused window. It also checks held-trigger export after history wraps, independent timebases, a clock reset, repeated sessions, invalid input and shutdown during acquisition.


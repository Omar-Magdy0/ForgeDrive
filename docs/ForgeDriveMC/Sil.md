# Software in the loop

The Host preset runs the application scheduler and generated driver interfaces against a virtual inverter and motor. Read the [runtime overview](index.md) for tick synchronization and the [position bindings](PosDriver.md) for sensor selection.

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

## Plant equations

The [plant](@${fdBase}$@/ForgeDriveMC/platform/host/sil.h) uses double precision. With pole pairs p, mechanical angle θ and speed ω, electrical angle is pθ and electrical speed is pω. Phase flux is permanent magnet flux ψ plus L times phase current i. The voltage balance includes winding and inverter resistance, back EMF, the speed-dependent inductance derivative and the current derivative.

The electrical solver uses backward Euler and eliminates the third phase current using the zero-sum constraint. Inverter discontinuities can trigger substeps. Developed torque combines magnet alignment and reluctance contributions, p times the sum of iᵀψ′ and ½iᵀL′i, with derivatives taken against electrical angle.

For combined motor and load inertia J and viscous damping B, the mechanical update is ω′ = (T − Tload + Jω/Δt)/(J/Δt + B), followed by θ′ = θ + Δtω′. Compare model torque with the controller's [current-based estimate](Foc.md). The plant has its own parameters and includes reluctance torque.

## Dependencies

The [host build](@${fdBase}$@/ForgeDriveMC/platform/host/platform.cmake) uses Threads, FreeRTOS, OpenGL, GLFW, ImGui, ImPlot and rtplot. HDF5 is optional. The [launcher](@${fdBase}$@/ForgeDriveMC/platform/host/platform.cpp) runs the scheduler on a worker and joins it during shutdown. See the [host MC3P decision](../fdlib/driver/adr/HostMc3p.md) for ownership.

## SIL visualization

The [host MC3P provider](@${fdBase}$@/ForgeDriveMC/platform/host/Mc3p.cpp) captures one row after each motor step. [SilScope](@${fdBase}$@/ForgeDriveMC/platform/host/SilScope.cpp) rounds simulation seconds to microseconds and supplies all 27 signals to a shared [rtplot group](../middleware/utils/RtPlot.md). Simulation timestamps advance trigger deadlines. Pausing the simulation stops both timeouts. A separate publisher runs approximately every 16 ms of host time. The main thread draws the [dashboard](@${fdBase}$@/ForgeDriveMC/platform/host/SilGui.cpp) from published frames. Pause holds the waveform while simulation, acquisition and the 1,000-step dashboard summary continue.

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


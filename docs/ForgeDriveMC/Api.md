# Control API

[Fdmc.proto](@${fdBase}$@/ForgeDriveMC/Fdmc/Fdmc.proto) defines the wire contract. [Handlers](@${fdBase}$@/ForgeDriveMC/PmsmControl/FdmcRpcDef.cpp) dispatch to motor 1 through [PmsmControl](@${fdBase}$@/ForgeDriveMC/PmsmControl/PmsmControlApi.cpp). Use the descriptor from the [same build](CodeGeneration.md). The service prefix is `Fdmc.Fdmc`.

SetModel takes PmsmModel. Other setters take the message named by the method suffix. ClearFault takes Fdrpc.Empty. The readiness gate returns a dispatch error before initialization. After dispatch, inspect `PmsmErrRet.err` for command acceptance. ConfigBad indicates invalid configuration or selection. ConfigNotAllowed indicates a state or feedback restriction. Getters take `Fdrpc.Empty` except GetPid, which takes `GetPidArg`.

## Commands and configuration

| Method | Behavior |
| --- | --- |
| SetControlMode | Select Idle, Foc or Scomm and the mechanical mode. Enter active modes from Idle with [ready feedback](Foc.md). Fault is a schema value rejected by this setter. |
| GetControlMode | Read the current motor and mechanical modes. |
| SetSetpoint | Set position in radians, speed in radians per second or torque in N·m. Unspecified reuses the current mechanical mode. An explicit selection changes that mode and active operation checks feedback. |
| GetSetpoint | Convert the current reference back to physical units for the selected mode. |
| SetModel | In Idle, update pole pairs through the position source, store the model and recompute inverse torque gain. |
| GetModel | Read the configured resistance, inductances, flux, inertia, friction and pole pairs. |
| SetConfigPwm | Check rate, dead time and duty bounds. Reject commissioning. Reconfigure MC3P through Sys and coordinate the [DAQ rate transition](Daq.md#ownership-and-concurrency). |
| GetConfigPwm | Read driver settings and the modulation index reconstructed from the effective duty span. |
| SetConfigAnalog | Require Idle and MC3P mode None. Compute and install bus and phase voltage and current scales from gains and offsets. |
| GetConfigAnalog | Read effective gains, offsets and the calibration flag. |
| SetPid | Compute and install gains for CD, CQ, Position or Speed. |
| GetPid | Select a controller by type and read reconstructed gains. An unknown selector returns zero gains with the requested type. |
| SetConfigScomm | In Idle, constrain injection voltages to the signed range, substitute ten for zero hfiN and cap sample cycles to keep the product within 65535. |
| GetConfigScomm | Read the effective [commissioning settings](Scomm.md). |
| ClearFault | Clear the mask without changing mode or references. |
| GetFault | Read the accumulated fault bits. |

## Observation

| Method | Behavior |
| --- | --- |
| GetPositionSensor | Read source, simulated flag, pole pairs, Q31 mechanical and Q15 electrical offsets, validity, reference, alignment and speed readiness. Hall adds order and timeout. Encoder adds counts per turn, speed bound, index reference and velocity window. Both report direction and delay. An unspecified source returns a dispatch error. |
| GetMechTele | Read mechanical angle in radians, speed in radians per second and torque estimated from q current. |
| GetElecTele | Read bus voltage, estimated bus current, current magnitude, power and electrical angle. |
| GetFocTele | Read d/q currents in amperes and voltage commands in volts. |

Each telemetry getter copies its own fields under a guard. Separate calls can span different scans. For synchronized samples use the [DAQ streams](Daq.md). For example, invoke `Fdmc.Fdmc.GetPositionSensor` with `{}` and compare the returned readiness with the intended mode before issuing a command.

## Client workflow

Use [ForgeTool](../ForgeTool/index.md) to connect to the target, check product and schema identity and launch its dashboard. The [Python client](../ForgeTool/Client.md) attaches to an existing service. Select the connected Fdmc device and start its dashboard explicitly if needed. Wait for DAQ readiness before recording.

The [SIL example](@${fdBase}$@/ForgeTool/python/examples_fdmc.py) reads GetModel, saves the CQ gains, changes them through read-modify-write, records Cd, Cq and Omega and restores the original PID in a finally block. It also arms an electrical-angle trigger. The example writes to a temporary directory and assumes a dedicated session. Its gain changes affect the running controller.

For a read-only inspection, use these calls with an existing device handle.

```python
print(device.rpc.Invoke("GetControlMode"))
print(device.rpc.Invoke("GetFault"))
print(device.rpc.Invoke("GetPid", {"type": "PidType_CQ"}))
```

The [configuration reference](Configuration.md) gives units, defaults and validation boundaries. The [commissioning result](Scomm.md) has no RPC accessor.

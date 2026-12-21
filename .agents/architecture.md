# Runtime path

Start with [Sys.cpp](../ForgeDriveMC/PmsmControl/Sys.cpp) for initialization, callback registration, task creation and rates. Use the [repository map](repository-map.md) for project boundaries.

```mermaid
flowchart LR
  ADC[Sync scan] --> PWM[PwmLoop]
  Timer[XMC timer] --> XMC[XmcLoop]
  XMC -->|FOC setpoints| PWM
  PWM --> P[PWM ring]
  XMC --> X[XMC ring]
  P --> L[lcom]
  X --> L
  L -->|DAQ and replies| TX[ABF transmit]
  RX[ABF receive] --> L
  L --> RPC[RPC callbacks]
  RPC -->|reply| L
  C[ctrl task] --> T[TaskLoop]
```

## Trace a control change

1. Check mode dispatch in [PmsmControl.cpp](../ForgeDriveMC/PmsmControl/PmsmControl.cpp). Follow the selected mode into [FOC](../ForgeDriveMC/PmsmControl/PmsmControlFoc.cpp) or [six-step commutation](../ForgeDriveMC/PmsmControl/PmsmControlScomm.cpp).
2. In FOC, XMC updates position feedback and derives current references according to the active mode. Position updates use a divider. The PWM loop transforms measured currents, checks faults, runs current control and produces modulation. Follow early returns when investigating stale telemetry.
3. The sampling callbacks push after each loop returns. PWM records the explicit PWM counter. XMC uses the codec's implicit counter. Use the stream's rate and synchronization data when correlating samples across streams.

## Timing and deployment

The initial configuration uses 20 kHz PWM and 4 kHz XMC. Check the applied configuration for runtime rates. The communication task runs every 1 ms and the control task every 5 ms. DrainDaq budgets up to 12 processing attempts per pass. An attempt can advance encoding without emitting a frame.

On host, the scheduler runs on a separate thread from the simulation UI. Follow [ownership](concurrency.md) when sharing state. On the desktop, check [current receiver integration](daq.md) before tracing a frame into a plot.

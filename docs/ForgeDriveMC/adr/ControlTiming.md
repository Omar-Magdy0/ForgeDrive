# Separate scan timing from mechanical regulation

**Status** Accepted

**Scope** PmsmControl, MC3P, XMC and the control task.

## Context and constraints

Current control needs synchronized measurements. Position and speed use slower updates and identification waits across scans.

## Alternatives considered

A single scan loop could run all regulators at PWM rate at increased per-scan cost. Historical alternatives are unknown. The rationale below is inferred from the implementation.

## Decision and rationale

Use the scan for phase commands, XMC for mechanical references and task calls for staged work. This keeps the measurement and output decision together.

## Consequences and reconsideration

References persist between timer events. Revisit the divider and gains when changing rates. Check reference handoff and callback ordering on each target.

## Evidence and related records

See the [implementation and limitations](../Foc.md) and [execution contexts](../Execution.md).

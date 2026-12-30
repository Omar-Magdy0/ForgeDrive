# Reuse the FOC voltage path for commissioning

**Status** Accepted

**Scope** Scomm, FOC and MC3P.

## Context and constraints

Identification requires known axis excitation and a current response under the same modulation constraints as normal operation.

## Alternatives considered

A dedicated injection path could control phase independently but would need its own modulation and fault handling. Historical alternatives are unknown. The rationale below is inferred from the implementation.

## Decision and rationale

Select voltage mode and reuse FOC transforms, checks and limits. Keep sample accumulation in PWM and estimate coefficients in the task.

## Consequences and reconsideration

Live angle and clipping affect estimates. Revisit the shared path if profiling requires a fixed frame or measured applied voltage. Verify interruption and output shutdown separately.

## Evidence and related records

See the [implementation and limitations](../Scomm.md) and [execution contexts](../Execution.md).

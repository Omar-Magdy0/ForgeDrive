# Bind position feedback through a common interface

**Status** Accepted

**Scope** Position providers, PmsmControl, generated bindings and the sensor inspection RPC.

## Context and constraints

The controller requires electrical phase for torque and additional guarantees for mechanical regulation. The available measurements depend on the target and sensor. Hall sectors, decoded counts and synthetic phase have different startup conditions.

## Alternatives considered

A controller could interpret each peripheral directly. That would place sensor-specific timing and validity checks in the control loops. A common angle alone would lose the distinction between estimated motion and a referenced measurement. Historical alternatives are unknown.

## Decision and rationale

Bind a PosDriver instance at composition time. The provider supplies a coherent feedback snapshot and electrical phase. PmsmControl evaluates readiness against the requested mechanical mode. The inferred rationale is to keep sensor interpretation local while applying the same operating policy across providers.

## Consequences and reconsideration

Build selection determines which peripheral events reach the application. A replacement must be ready, match pole pairs and bind while idle. Revisit the contract if a future transition needs simultaneous acquisition or continuity while driving.

## Evidence and related records

See [position feedback](../PosDriver.md), [mode dispatch](../Foc.md), [position tests](@${fdBase}$@/ForgeDriveMC/PosDriver/test_PosDriver.cpp) and [platform ownership](../../fdlib/driver/adr/PlatformOwnership.md).

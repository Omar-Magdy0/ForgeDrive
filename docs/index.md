# ForgeDrive

Welcome to the ForgeDrive engineering documentation.

ForgeDrive is an open-source embedded systems engineering platform encompassing portable drivers, reusable C/C++ middleware, real-time execution, communication protocols, RPC, high-speed data acquisition, host-side engineering tools, simulation and verification, with motor control as a principal application domain.

This documentation serves as the technical reference for understanding, developing, extending, and verifying the platform.

## System Overview

Start with the component that owns the behavior you want to understand.

| Component | Responsibility |
| --- | --- |
| **[ForgeDriveMC](ForgeDriveMC/index.md)** | Motor control firmware, control algorithms, estimation, commissioning, and application-level integration. |
| **[fdlib](fdlib/index.md)** | Reusable embedded drivers, middleware, communication protocols, and software utilities. |
| **[ForgeTool](ForgeTool/index.md)** | Host-side configuration, communication, data acquisition, diagnostics, and engineering tools. |
| **[Dvp](Dvp/index.md)** | Standalone driver verification procedures with a shared ASCII command interface on Host and embedded targets. |

The platform targets embedded microcontrollers while supporting host-native execution for software-in-the-loop simulation, development, and verification.

## Engineering Documentation

Start here to understand how the project is structured, developed, and maintained.

| Document | Description |
| --- | --- |
| [Architecture](Architecture.md) | System decomposition, component responsibilities, interfaces, and execution architecture. |
| [Engineering Rules](EngineeringRules.md) | Engineering principles, implementation constraints, and design requirements. |
| [Naming Conventions](Naming.md) | Naming conventions and source code organization. |
| [Verification](Verification.md) | Testing methodology, simulation, hardware validation, and verification workflows. |
| [Documentation](Documentation.md) | Documentation structure, ownership, conventions, and maintenance requirements. |
| [Contributing](CONTRIBUTING.md) | Development practices and contribution workflows. |

## Technical Reference

Technical documentation is organized according to the components and subsystems of the platform.

### Motor Control

ForgeDriveMC encompasses:

- Motor control algorithms and modulation.
- Current, speed, and position regulation.
- Rotor position and velocity estimation.
- Motor startup and commissioning.
- Protection and fault management.
- Real-time execution and hardware integration.

### Embedded Infrastructure

fdlib provides the underlying software infrastructure used by ForgeDriveMC and other embedded applications.

Its responsibilities include:

- Hardware abstraction and peripheral drivers.
- Platform-independent software utilities.
- Communication and application framing.
- Remote procedure calls.
- [Data acquisition](fdlib/middleware/Daq.md).
- Concurrency and synchronization primitives.

### Host Engineering Tools

ForgeTool provides the host-side interface to the embedded platform, supporting configuration, diagnostics, data acquisition, and development workflows.

## Verification and Validation

Verification is an integral part of ForgeDrive development rather than a separate downstream activity.

The project employs multiple complementary verification methods:

- Host-native unit and integration testing.
- Software-in-the-loop simulation.
- Embedded target verification.
- Runtime instrumentation and data acquisition.
- Hardware validation and real-motor experimentation.

Refer to the [Verification documentation](Verification.md) for the verification strategy and applicable workflows.

## Architectural Decisions

Engineering decisions and their associated rationale are maintained alongside the implementation.

Decision records capture the context, constraints, alternatives, trade-offs, and consequences associated with significant architectural and implementation decisions.

These records preserve accumulated engineering knowledge and provide context for future development, maintenance, and review.

## Documentation Philosophy

The documentation is maintained alongside the source code and is intended to remain useful to both human developers and automated development tools.

It distinguishes between:

- Current implementation and supported behavior.
- Architectural intent and engineering requirements.
- Proposed changes and future work.
- Historical decisions and their rationale.

Documentation should evolve with the implementation and should not imply that planned functionality has already been implemented or verified.

Refer to the [Documentation guidelines](Documentation.md) for further information.

---

*ForgeDrive — Embedded motor control, software infrastructure, and engineering tools.*

# 005 — Consumers implement host MC3P behind the embedded API

**Status** Accepted

**Scope** [MC3P](../fdlib/driver/Mc3p.md) and its [host integration](../fdlib/driver/Host/Host.md).

## Context and decision

Consumers need different motor models, simulation fidelity and co-simulation arrangements. Keep the generated driver API common across embedded and host builds. Each consumer supplies its own host implementation. A mandatory motor model in fdlib would constrain those choices.

## Consequences and reconsideration

Control code can use the same interface across targets. Each provider owns its simulation assumptions and verification. Matching signatures alone cannot establish timing or physical fidelity. See an [example provider](@${fdBase}$@/ForgeDriveMC/platform/HOST/Mc3p.cpp).

Revisit optional shared helpers if multiple providers duplicate integration work. Keep model selection and fidelity under consumer control.

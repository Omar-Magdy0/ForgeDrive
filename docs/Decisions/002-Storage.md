# 002 — Publish typed channel arrays together

**Status** Accepted

**Scope** DAQ registry, producer and incremental consumer.

## Context and constraints

A tick contains heterogeneous values. The design preserves compile-time type deduction, bounded memory, one producer and one consumer. Additional sample copies increase memory use.

## Decision and rationale

Retain registry-derived tuples and non-interleaved typed arrays. Publish all fields with one head and reserve a common range until the final channel is encoded. This permits direct channel reads across at most two spans. A separate staging buffer was excluded by the memory constraint. No comparative benchmark is recorded.

## Consequences and reconsideration

A delayed consumer holds all fields. Overflow drains the consecutive run before admitting new samples. Revisit the ownership model if independent clocks or multiple consumers become requirements.

See the [producer contract](../fdlib/middleware/Daq.md#producer-and-consumer-contract), [implementation](../../fdlib/middleware/Daq/Daq.tpp) and [framing decision](003-Framing.md).

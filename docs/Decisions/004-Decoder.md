# 004 — Share a portable decoder with caller-owned storage

**Status** Accepted

**Scope** DAQ stream decoding and receiver integration.

## Context and constraints

Receivers have different memory budgets. They need consistent malformed-frame handling, loss detection and synchronized publication. Separate implementations per platform or memory model were considered.

## Decision and rationale

Use one [StreamDecoder](@${fdBase}$@/fdlib/middleware/Daq/DaqDecoder.h) per stream with caller-supplied descriptors and scratch space. Keep transport routing, discovery orchestration and presentation outside the codec. This shares validation and recovery while allowing each caller to size storage.

## Consequences and reconsideration

Callers retain descriptors and consume a complete batch before the next decode. An undersized buffer can invalidate a stream. Revisit the interface if measured memory limits prevent staging a complete batch. Preserve synchronized publication in any alternative.

See [decoder contract](../fdlib/middleware/Daq.md#using-the-production-decoder), [regression cases](@${fdBase}$@/test/middleware/test_daq.cpp) and [framing](003-Framing.md).

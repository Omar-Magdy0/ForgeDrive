# 003 — Keep packing independent of block framing

**Status** Accepted

**Scope** DAQ over ABF, discovery and receiver compatibility.

## Context and constraints

Encoding must progress incrementally with bounded memory. Bandwidth efficiency follows simplicity, memory and deterministic processing. Block aggregation and packing-specific header metadata were explicitly excluded.

## Decision and rationale

Carry one block per payload. Select packing through channel discovery independently of prediction. Fall back to raw when compression cannot reduce the body. This keeps the common header stable and bounds output by raw size for samples.

## Consequences and reconsideration

Each block pays framing overhead. Older readers may silently assume Simple-8b. A Sync restores predictor state without supplying descriptors. Revisit negotiation if mixed-version deployment requires reliable capability detection. Require interoperability and loss tests before changing the contract.

See the [schema](../../fdlib/middleware/Daq/Daq.proto), [wire format](../fdlib/middleware/Daq.md#discovery-and-wire-format), [storage](002-Storage.md) and [decoder](004-Decoder.md).

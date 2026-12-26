# Multiplex services with compact, incremental ABF framing

**Status** Accepted

**Scope** ABFv0 framing on a shared byte stream.

## Context and constraints

Several services must share one communication channel. Input can arrive in fragments, and embedded endpoints have limited RAM and processing time. The receiver needs enough information to route a frame, bound the work and recover synchronization after loss.

## Decision and rationale

Use a fixed five-byte header, in-place payload encoding and a resumable reader.

| Choice | Engineering rationale |
|---|---|
| One service ID per frame | Software multiplexing lets services share a transport. The caller serializes complete frames and routes each decoded payload by ID. |
| Zero sync marker and first MCOBS code in the header | The encoder replaces payload zeros with distances in the original storage. The encoded body retains its length, so transmission needs no second payload-sized buffer. |
| One-byte length and incremental decoding | The reader can check capacity up front and resume from saved positions. It restores zeros directly into caller storage without buffering the whole encoded frame or rescanning earlier fragments. |
| CRC-8/AUTOSAR over service ID, length and first code | These fields determine the destination, payload boundary and first zero location. Checking them before payload decoding helps reject corrupted framing decisions at a fixed cost independent of payload length. |

## Trade-offs and reconsideration

ABFv0 carries 1–254 payload bytes per frame. Short messages pay the same five-byte overhead. Encoding modifies the source, so callers that need the original bytes must preserve them. A receiver still needs space for a decoded payload. Scheduling and fairness between services belong to the caller.

The CRC excludes the sync marker and payload. A changed payload can pass framing checks. Services requiring payload integrity must provide it separately. Revisit framing if payload limits, recovery requirements or error detection needs change. Changes to field layout or CRC coverage require an explicit peer compatibility plan.

## Evidence and related decisions

See the [wire contract](../Abf.md#wire-format), [implementation](@${fdBase}$@/fdlib/middleware/Abf.c), [wire vectors](@${fdBase}$@/fdlib/test/middleware/test_abf.c) and [stream tests](@${fdBase}$@/fdlib/test/middleware/test_ABFStream.cpp). The [DAQ framing decision](Framing.md) governs how one service uses ABF.

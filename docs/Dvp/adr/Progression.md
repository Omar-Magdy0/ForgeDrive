# Give the command handler control of test progression

**Status** Accepted

**Scope** Dvp foreground execution, procedure hooks and observable step results.

## Context and constraints

A client can queue several commands in one transfer. Each step must reach the procedure before the next command changes the index. A client also needs to distinguish command acceptance, the end of observation collection and the end of a procedure.

## Alternatives considered

Draining all queued lines before running the procedure can skip intermediate steps. Advancing inside `TEST` makes reporting change the index observed by status queries. A separate active flag and abort hook would introduce another representation of whether a procedure is running.

## Decision and rationale

Use `testIdx` as the single position, with zero inactive. Process at most one complete line before calling `PcdLoop(testIdx)` for a nonzero index. The step command advances the index and acknowledges it. `TEST` records the reported index so repeated passes can skip completed work. The procedure closes observation collection separately. The PC evaluates the observations.

Abort, reset and completion restore index zero, reset report numbering and call `PcdDeinit()`. Reset also calls `PcdInit()`. This keeps restart behavior consistent even when a client aborts and immediately requests the first step again.

## Consequences and reconsideration

An abort waits for foreground control to return. It cannot interrupt a blocking test. An execution error leaves its index observable, and `END` carries no aggregate verdict. Repeating a step command advances again. Revisit this design if a procedure requires preemption or a client needs duplicate request detection.

## Evidence and related records

See the [execution model](../index.md#execution-model), [command and report semantics](../Protocol.md#commands), [dispatch and reporting](@${fdBase}$@/Dvp/Dvp.cpp) and the [Host walkthrough](../index.md#run-the-timer-procedure-on-host).

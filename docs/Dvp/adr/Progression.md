# Give the command handler control of test progression

**Status** Accepted

**Scope** Dvp foreground execution, procedure hooks and observable step results.

## Context and constraints

A client can queue several commands in one transfer. Each step must reach the procedure before the next command changes the index. A client also needs to distinguish test entry, the end of declarations, the end of observation collection and normal termination.

## Alternatives considered

Draining all queued lines before running the procedure can skip intermediate steps. Advancing inside `TEST` makes reporting change the index observed by status queries. A separate active flag and abort hook would introduce another representation of whether a procedure is running.

## Decision and rationale

Use `testIdx` as the single position, with zero inactive. Process at most one complete line before calling `PcdLoop(testIdx)` for a nonzero index. The step command advances the index. The named test announcement or terminal `END` confirms the transition directly. A generic acknowledgement could also be mistaken for a report boundary or an abort response. `TEST` records the reported index so repeated passes can skip completed work.

A cyclic test can publish measurements after its entry pass. `EEND` closes declarations on entry. `REND` closes DUT reporting and lets the PC request missing observations without guessing whether another report is pending. The existing expectation index uses zero for closed declarations. Expectations carry their own limits and reports refer to their test-local indices. The PC evaluates reported and externally supplied values together.

Abort, reset and completion restore index zero, reset report numbering and call `PcdDeinit()`. Reset also calls `PcdInit()` and returns the procedure identifier and test count derived from the terminal index. The client requests both at session initialization because a boot message could precede connection. Abort returns `ABORTED` and normal termination returns `END`.

## Consequences and reconsideration

An abort waits for foreground control to return. It cannot interrupt a blocking test. An execution error leaves its index observable, and `END` carries no aggregate verdict.

DvpBench controls when to send the next step. `EEND` fixes the set of required observations and `REND` identifies when the DUT has finished reporting. Together these markers let DvpBench determine what remains to verify before advancing. The DUT executes each step command immediately, so an explicit early advance must leave an incomplete result. The [recovery policy](../Protocol.md#completeness-and-recovery) requires a fresh initialization after interruption.

## Evidence and related records

See the [execution model](../index.md#execution-model), [command and report semantics](../Protocol.md#commands), [dispatch and reporting](@${fdBase}$@/Dvp/Dvp.cpp) and the [Host walkthrough](../index.md#run-the-timer-procedure-on-host).

# Contributing to ForgeDrive

This workflow applies to human contributors and AI agents.

1. Find the owner and affected consumers in the [architecture index](Architecture.md).
2. Read the [engineering rules](EngineeringRules.md), relevant module contracts and [decisions](Decisions/README.md).
3. Trace the active caller through declarations, implementation, generated interfaces and tests. Check the working tree for changes already in progress.
4. Define the problem, intended behavior, compatibility impact and acceptance checks. Separate unrelated cleanup. Apply the [mandatory rule for missing reusable infrastructure](EngineeringRules.md#missing-reusable-infrastructure) when a dependency is absent.
5. Make focused changes at the owning source. Preserve others' work and keep generated output traceable to its inputs.
6. Select checks from [verification](Verification.md). Exercise the affected boundary and its failure paths.
7. Follow the [documentation policy](Documentation.md). Update the owning specification, navigation and significant decision records together.
8. Report what changed, commands and configurations used, results, remaining gaps and unresolved questions.

## When a contract changes

Explain the old and proposed behavior, affected callers or peers, rationale and alternatives. For a breaking change, identify migration order, support for mixed versions, detection of incompatible inputs and recovery or rollback. For a boundary change, show the new dependency direction, ownership and resource impact. Seek agreement on disputed intent before implementing it. Keep proposals separate from accepted decisions and retain superseded records.

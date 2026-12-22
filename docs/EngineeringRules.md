# Engineering rules

Apply these rules within the [owning component](Architecture.md). A **requirement** protects an established boundary, contract or contribution obligation. A **preference** guides choices among valid designs. A **recommendation** is a useful technique when applicable. Existing examples alone do not establish a requirement.

## Requirements

| Domain | Constraint |
|---|---|
| Independence and portability | Keep fdlib independent of consumers. Keep application policy with its owner and platform-specific behavior behind the appropriate boundary. Identify any required compiler, representation or device capability. |
| Interfaces and compatibility | Preserve documented behavior, public declarations, wire IDs, field meanings, defaults and ordering unless the change explicitly covers migration. Flag discrepancies before changing a contract. Preserve upstream attribution and [licensing](Licensing.md). |
| Execution and resources | Respect the owning context's deadlines, allocation constraints and blocking rules. Keep real-time work bounded. State where deferred work resumes and what happens at capacity. No universal deadline or heap policy is established for every executable. |
| Concurrency and lifetime | Preserve documented producer and consumer counts, publication ordering and exclusive access. Keep borrowed storage valid until release. Identify who may reuse buffers after success, partial progress, failure or cancellation. |
| Numerical behavior | Preserve specified units, scaling, representation, rounding, saturation and intentional wrap. Check intermediate ranges before narrowing. A fixed-point suffix alone does not define the physical scale. |
| Errors and recovery | Respect specified failure and retry semantics. Validate untrusted lengths, ranges and indices before dependent access. Expose partial results only as permitted by the interface. |
| Generation | Change the owning [inputs](CodeGeneration.md), regenerate affected artifacts and review the output. Preserve the distinction between tracked bindings and disposable build products. |
| Scope and evidence | Keep unrelated refactors separate. Follow the [documentation policy](Documentation.md), update affected contracts and record consequential decisions. Perform appropriate [verification](Verification.md) and disclose limitations. |

## Preferences

In order, favor simplicity and correctness, low RAM use, deterministic and efficient processing, then bandwidth efficiency. A smaller payload does not justify violating an execution or memory budget.

- Prefer the smallest change that preserves the boundary. Reuse established containers, synchronization and transport facilities when their contracts fit.
- Separate declarations from definitions where practical. Keep type-dependent work in templates and share ordinary code in source files to limit duplication.
- Prefer explicit ownership and predictable storage on embedded paths. Explain new buffers, allocations, queues, dependencies or separate platform implementations in terms of the problem they solve.
- Follow [naming](Naming.md), the [formatter configuration](../.clang-format) and neighboring code. Treat public renames as compatibility changes.

## Recommendations

- Trace one value across each changed boundary. Write down the writer, reader, valid range, lifetime and recovery action.
- Compare an optimization against a reproducible baseline. Include worst-case input, code size, peak memory and latency as relevant. Distinguish estimates from measurements.
- Check dependency versions, footprint, platform support, licensing and reproducibility before adopting or upgrading a dependency. Isolate vendor churn from functional changes.
- Add a regression case that fails under the original defect. For an ambiguous requirement, record the competing interpretations and the decision needed.

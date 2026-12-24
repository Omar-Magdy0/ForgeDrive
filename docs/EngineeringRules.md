# Engineering rules

Apply these rules within the [owning component](Architecture.md). A **requirement** protects an established boundary, contract or contribution obligation. A **preference** guides choices among valid designs. A **recommendation** is a useful technique when applicable. Existing examples alone do not establish a requirement.

## Requirements

| Domain | Constraint |
|---|---|
| Independence and portability | Keep fdlib independent of consumers. Keep application policy with its owner. Resolve hardware differences [behind the driver API](fdlib/driver/adr/PlatformOwnership.md) and keep shared consumer paths platform-agnostic. Identify any required compiler, representation or device capability. |
| Interfaces and compatibility | Preserve documented behavior, public declarations, wire IDs, field meanings, defaults and ordering unless the change explicitly covers migration. Flag discrepancies before changing a contract. Preserve upstream attribution and [licensing](Licensing.md). |
| Execution and resources | Respect the owning context's deadlines, allocation constraints and blocking rules. Keep real-time work bounded. State where deferred work resumes and what happens at capacity. No universal deadline or heap policy is established for every executable. |
| Concurrency and lifetime | Preserve documented producer and consumer counts, publication ordering and exclusive access. Keep borrowed storage valid until release. Identify who may reuse buffers after success, partial progress, failure or cancellation. |
| Numerical behavior | Preserve specified units, scaling, representation, rounding, saturation and intentional wrap. Check intermediate ranges before narrowing. A fixed-point suffix alone does not define the physical scale. |
| Errors and recovery | Respect specified failure and retry semantics. Validate untrusted lengths, ranges and indices before dependent access. Expose partial results only as permitted by the interface. |
| Generation | Change the owning [inputs](CodeGeneration.md), regenerate affected artifacts and review the output. Preserve the distinction between tracked bindings and disposable build products. |
| Scope and evidence | Keep unrelated refactors separate. Follow the [documentation policy](Documentation.md), update affected contracts and record consequential decisions. Perform appropriate [verification](Verification.md) and disclose limitations. |

### Missing reusable infrastructure

**Mandatory for all developers and agents. Discovering a missing dependency does not authorize its design or implementation.** This applies to reusable infrastructure and foundational primitives, including delay sources, timebases, synchronization and platform services. Architectural integrity takes precedence over immediate feature completion and successful compilation.

1. **Confirm the gap.** Check the owning API, configuration, bindings and initialization. Use an existing service when available. Never compensate for missing infrastructure with a local implementation, duplicate logic, build workaround or extra edge-case handling in a consumer.
2. **Expose the dependency.** Reuse or introduce only the smallest integration point consistent with the owning contract. Prefer a weak callback when the architecture supports it. Mark the dependency with a `TODO` identifying the missing capability and its owner in the maintained source or generator template.
3. **Keep failure visible.** A placeholder must explicitly signal unavailability or prevent the dependent operation from proceeding. Never simulate success, conceal a mandatory dependency or let a wait hang. If no suitable integration point exists, stop the affected work, report the blocker and request an engineering decision. Leave the build blocked if necessary.
4. **Request a separate engineering task.** Link an existing request or explicitly request one in the change report. Describe the required behavior, affected consumers, impact and acceptance checks. A `TODO` alone is insufficient. Report blocked verification separately.

Design and implementation require explicit authorization for the infrastructure task. Design the capability independently at its owner, considering its architectural responsibilities, lifecycle and potential consumers beyond the immediate caller.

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

# Engineering review in ForgeDrive

Start with the [project priorities](../AGENTS.md). For a change that crosses layers, follow one value from its producer to its last consumer. Record the contract at each handoff in the test or code that owns it.

## Choose the smallest change

- For a new channel, start at the registry in [Sys.h](../ForgeDriveMC/PmsmControl/Sys.h). Check tuple order at the corresponding Push, discovery metadata and decoding of a changing value. A new channel using an existing representation can reuse the wire format.
- For a new RPC, trace the schema through [generation](code-generation.md), the firmware callback and host dispatch. Check invalid input before narrowing an ID or indexing an array. Exercise the error response as well as success.
- For a board-specific change, locate the selected driver configuration and its template before editing emitted C++. For a shared algorithm, keep hardware access at the existing driver boundary.

## Account for cost

For a ring of capacity N, estimate sample storage as N times the sum of channel element sizes. The five 16-bit PWM fields cost 10 bytes per slot before control state and alignment. Count any scratch buffer separately and check whether it lives on a task stack, in static storage or per instance. Compare target map files for actual linked size changes.

For interrupt work, count worst-case operations per sample. For task work, identify what limits each invocation and where progress resumes. Exercise a stalled consumer. Report hardware timing only when measured on the relevant configuration.

## Verify at the changed boundary

Run [host tests](../tools/test.sh) for shared behavior. A schema change also needs the [binding check](../tools/check-generated.sh) and affected application builds. A change to interrupt masking needs target validation. Report the selected platform, commands, failures and outstanding hardware checks.

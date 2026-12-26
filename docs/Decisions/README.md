# Writing architecture decisions

An architecture decision record (ADR) explains the constraints, alternatives and trade-offs behind a choice. The [owning specification](../Documentation.md) describes the resulting behavior.

Browse the decisions linked from [Driver](../fdlib/driver/index.md), [Middleware](../fdlib/middleware/index.md#architecture-decisions), [ForgeDriveMC](../ForgeDriveMC/index.md#related-decisions), [ForgeTool](../ForgeTool/index.md#related-decisions) and [Dvp](../Dvp/index.md#architecture-decisions).

## Add a record

- Copy the [template](Template.md) into the owning component’s `adr/` directory. Use a descriptive filename such as `HostMc3p.md` and a plain title without a numeric prefix.
- Link the record directly from the relevant specification and the component’s **ADRs** submenu in `zensical.toml`. Keep the directory for records only. Other components can link to the same record from their own overview.
- Mark a new idea **Proposed** until agreed. Document known alternatives and identify missing evidence. Mark an established decision **Accepted** and link supporting declarations, tests or policy.

## Supersede a record

When reversing a decision, write a new record, mark the earlier one **Superseded** and link both directions. Keep the original rationale available. Retain **Rejected** proposals when their rationale matters.

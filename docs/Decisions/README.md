# Architecture decisions

Preserve the reasons behind consequential choices here. The [documentation policy](../Documentation.md) assigns behavior to the owning specification. Records explain why a boundary or trade-off exists. These entries recover existing choices without assigning undocumented dates or authors.

| ID | Status | Scope |
|---|---|---|
| [001 — Bind driver resources at build time](001-Generation.md) | Accepted | Driver ownership, specialization and peripheral bindings |
| [002 — Typed channel storage](002-Storage.md) | Accepted | DAQ capture and ownership |
| [003 — Independent packing and framing](003-Framing.md) | Accepted | DAQ protocol and recovery |
| [004 — Portable decoder](004-Decoder.md) | Accepted | DAQ reception and allocation |
| [005 — Consumer-owned host MC3P](005-HostMc3p.md) | Accepted | Simulation ownership and shared driver API |
| [006 — Runtime and compile-time driver polymorphism](006-DriverDispatch.md) | Accepted | ID dispatch, template specializations and event binding |
| [007 — Compact, incremental ABF framing](007-Abf.md) | Accepted | Software multiplexing, in-place encoding and header CRC |

## Maintenance

1. Copy the [template](Template.md) to the next unused numbered filename. Link it here and from the owning specification where useful.
2. Mark a new idea **Proposed** until agreed. Record known alternatives only. Identify missing evidence and separate observed consequences from original intent.
3. Mark an established choice **Accepted** and link supporting declarations, tests or policy. Keep the table and record consistent.
4. For a reversal, create a new record, mark the old one **Superseded**, and link both directions. Keep the original ID and rationale discoverable. Retain rejected proposals as **Rejected** when their rationale matters.

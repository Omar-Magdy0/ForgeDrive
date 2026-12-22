# Documentation Policy

> Shared engineering documentation standard for developers and coding agents.
> This file defines how to discover, generate, review, organize and maintain documentation.
> Apply it within the requested scope; it does not authorize source-code or architecture changes.

## Navigation

| Section | Use it when |
|---|---|
| [1. Architecture and ownership](#1-architecture-and-ownership) | Determining which project owns a concept |
| [2. Sources of truth](#2-sources-of-truth) | Resolving what to document and where |
| [3. Documentation organization](#3-documentation-organization) | Adding pages or navigating the documentation |
| [4. Module documentation](#4-module-documentation) | Documenting a library module or application subsystem |
| [5. Public API documentation](#5-public-api-documentation) | Building a discoverable API reference |
| [6. Specialized coverage](#6-specialized-coverage) | Documenting infrastructure, drivers and domain algorithms |
| [7. Consumer documentation](#7-consumer-documentation) | Documenting application-specific integration |
| [8. Generation workflow](#8-generation-workflow) | Creating or updating documentation from the repository |
| [9. Quality and maintenance](#9-quality-and-maintenance) | Reviewing documentation before accepting it |

## 1. Architecture and ownership

### fdlib

fdlib is reusable embedded-systems infrastructure, not an application-specific support library.
Its identity, interfaces, documentation and architectural rationale must be independent of its current consumers.

The library is organized into the following functional domains:

| Domain (relative to fdlib) | Responsibility |
|---|---|
| `middleware/` | Reusable middleware components, associated protocols and abstractions |
| `fd/` | Core data structures, primitives, atomic APIs and related foundational facilities |
| `math/` | Controllers, fixed-point math and numerical algorithms |
| `driver/` | Multiplatform, vendor-agnostic driver APIs and platform implementations |

The driver system includes code-generation infrastructure: Jinja template metaprogramming,
the FDGEN preprocessor and vendor IP/feature-set digestion.
It builds on vendor HALs and enables behavioral drivers through appropriate abstractions.
Inspect the actual implementation to determine how these mechanisms relate and which paths use them.

### Dependency direction

- Consumers may depend on fdlib; fdlib must not be described as depending on those consumers.
- ForgeDriveMC and ForgeTool are distinct users of reusable infrastructure, not the definition of fdlib.
- Do not assume all fdlib components are used by either application, or that the two applications use them identically.
- Library documentation must not mention specific consumers merely to explain a library API or its purpose.
- Where usage needs illustration, use small, standalone, application-neutral examples.
- Application-specific configuration, scheduling, integration, policy and data mappings belong to the respective consumer.
- If current code appears to violate an intended boundary, report the discrepancy; do not silently rewrite the architecture in documentation.

## 2. Sources of truth

Use one canonical source for each kind of information. Do not create separate human and AI knowledge bases.

| Information | Canonical authority |
|---|---|
| API declarations, types and signatures | Public headers or equivalent declarations |
| Generated declarations | Actual generated interface; generation inputs define how it is produced |
| Intended behavior, requirements and invariants | Maintained module specification |
| Actual implementation behavior | Source and generated implementation |
| Protocol and serialization schema | Applicable normative schema or protocol specification |
| Design rationale | Module design section or linked decision record |
| Build, verification and usage commands | Maintained executable configuration/scripts, explained in docs |
| Evidence of conformance | Tests and recorded verification results |

Code shows what the implementation does; a specification establishes what it is intended to do.
Tests provide evidence rather than replacing the specification.
If sources disagree, flag the disagreement and distinguish intended behavior from observed behavior.
Never elevate inferred implementation details to guaranteed public contracts without evidence or approval.

### Information density

- Explain semantics, constraints, use and rationale rather than translating code into English.
- Cite declarations instead of reproducing entire headers or class layouts.
- Keep essential API contracts near the relevant API index or link directly to their canonical section.
- Do not repeat explanations across overviews, modules, API tables and examples.
- Use inline comments when a non-obvious local implementation detail needs explanation.
- Generated API references are optional; repetitive Doxygen annotations are not a requirement.
- Prefer readable Markdown, diagrams when useful, and existing repository tooling over a new documentation stack.

## 3. Documentation organization

### Ownership boundaries

Prefer documentation that lives with its owning project and can travel with it.
Preserve the repository's existing layout where practical; discover real paths before adding files.
The following is a conceptual organization, not a prescribed relocation of the repository:

```text
Documentation.md                 # This shared policy
fdlib/
  docs/
    README.md                    # fdlib navigation and independent overview
    architecture.md              # Library-wide design, boundaries and conventions
    fd/                          # Core primitives and data structures
    middleware/                  # Component specifications and protocol docs
    math/                        # Numerical and controller specifications
    driver/                      # Driver model, generation and platform support
ForgeDriveMC/
  docs/
    README.md                    # Application navigation
    ...                          # Firmware-specific behavior and integration
ForgeTool/
  docs/
    README.md                    # Application navigation
    ...                          # Host-specific behavior and integration
```

A small domain may use one page rather than a directory.
A large component may split into linked architecture, API, protocol or verification pages.
Use stable, descriptive filenames consistent with the existing repository.

### Documentation navigation

Each owning project has a discoverable documentation index, preferably Markdown.
The index is a map of existing documents, not a second copy of their content.

| Component or topic | Document | Scope / when to read |
|---|---|---|
| Example module | Relative link to its actual Markdown page | Responsibilities and public contracts |
| Example protocol | Relative link to its normative specification | Encoding, compatibility and recovery |
| Example workflow | Relative link to its procedure | Commands and verification |

Replace example rows with discovered components and valid links.
Include relevant API, protocol or verification pages in the index where useful.
A Markdown table is the default shared navigation format; use CSV only when tooling genuinely requires it.
If a machine-readable index becomes necessary, generate it from the canonical navigation metadata.
Do not manually maintain parallel Markdown and CSV lists.

### Entry points

- Project README: introduce the project and link to its documentation index.
- Documentation index: route readers to domain and module specifications.
- Module page: explain behavior and provide API links, examples and verification.
- AGENTS.md, where present: instruct agents to follow this policy and read relevant linked documents.
- Keep agent-only operating instructions separate from shared technical contracts.

## 4. Module documentation

Use the following adaptable section structure; omit sections that add no useful information.
A module may be a reusable fdlib component or an application-owned subsystem.

| Section | Expected content |
|---|---|
| Purpose and scope | What the module provides, and what it deliberately does not provide |
| Architecture | Boundaries, dependencies, relationships and important data/control flow |
| Behavior | State transitions, externally observable semantics and guarantees |
| Execution model | Allowed contexts, concurrency, ownership, timing and allocation |
| Public API | Linked index of entry points and non-obvious API contracts |
| Data representation | Units, ranges, scaling, formats and encoding conventions |
| Errors and recovery | Failure reporting, invalid input, overflow, reset and recovery |
| Configuration | Supported settings, defaults and constraints, when established |
| Usage | Minimal realistic examples exercising the public interface |
| Rationale | Important trade-offs, alternatives or links to decision records |
| Verification | Relevant tests, reproducible checks and acceptance criteria |

Lead with the purpose and public behavior. Internal implementation detail is secondary.
Show sequences, state diagrams or data flow when a diagram is clearer than prose.
Do not mechanically fill empty headings with generic text.

Distinguish public contracts from internal implementation choices.
Specify ownership, lifetime, initialization order, reset behavior and state assumptions if material.
Use explicit units and reference frames; avoid ambiguous words such as "fast", "safe" or "efficient" alone.
State constraints precisely, qualifying platform-dependent or configuration-dependent behavior.

## 5. Public API documentation

### Discoverability

Where appropriate, provide a compact public API table for each module.
Group related operations by purpose, rather than alphabetically listing every symbol.
Lead readers from an operation to its declaration and behavioral contract with minimal searching.

| API / operation | Declaration / signature | Behavior and contract |
|---|---|---|
| `Initialize` | Link to real header; concise signature if useful | Preconditions, resulting state and return semantics |
| `Push` | Link to real header; identify overload if needed | What is accepted, ownership, failure and execution context |
| `Process` | Link to real header | Progress guarantees and relevant state transitions |
| `Reset` | Link to real header | State effects and concurrency restrictions |

These rows illustrate the format only; they are not actual fdlib API declarations.
Replace them with verified public symbols or omit the table when it would add no value.

### API table rules

- Use exact public names, namespace/class qualifiers and meaningful overload distinctions.
- Link to the actual declaration using repository-relative Markdown links; anchor to symbols where reliably supported.
- If a renderer cannot link to a symbol directly, link to its header and give the exact searchable symbol name.
- Include an exact concise signature when it materially aids discovery; otherwise avoid duplicating declaration text.
- Link complex operations to local contract sections rather than overcrowding a table cell.
- Cover the supported public API surface, including meaningful types and configuration objects, not every helper.
- Avoid fake links, unstable generated line anchors, or links to files that have not been discovered.
- Do not conflate an implementation-specific backend function with the portable public API.

### Behavioral API contracts

Document relevant guarantees that cannot be inferred reliably from the signature:

- Preconditions and valid state transitions; postconditions and side effects.
- Return values, error reporting, partial progress and failure atomicity.
- Execution context: ISR, task, thread, or initialization only.
- Producer/consumer assumptions, reentrancy, synchronization and ordering requirements.
- Buffer ownership, aliasing, memory lifetime, alignment and sizing.
- Blocking, allocation and complexity constraints; timing bounds only if established.
- Numeric units, fixed-point formats, saturation, rounding and overflow semantics.
- Configuration dependencies, portability limitations and compatibility requirements.

Use short usage snippets where they explain an interaction better than prose.
Examples must use verified API names and signatures; label pseudocode explicitly.
Avoid promising unsupported behavior merely because it would make a convenient example.

## 6. Specialized coverage

### Core infrastructure: fdlib/fd

For containers, queues and foundational primitives, emphasize capacity semantics, memory ownership,
lifecycle, concurrency models, ordering, wraparound, failure behavior and applicable complexity.
For atomic APIs, document supported operations, memory ordering and execution-context assumptions.
Do not claim that a primitive is universally lock-free, ISR-safe or thread-safe without evidence.
Explain platform-dependent guarantees and link to verified tests when available.

### Middleware: fdlib/middleware

Describe module boundaries, dependencies, public APIs and event/data flow.
For protocols and codecs, document framing, wire fields, byte order, sizes, versioning,
state synchronization, error handling, resynchronization and malformed-input behavior where applicable.
Use byte/bit diagrams, tables and small reference vectors where they improve precision.
Keep transport, protocol, compression and application policy distinct according to the actual architecture.
For RPC or DAQ, distinguish reusable mechanisms from any application-specific service or channel definitions.
Link to canonical schemas rather than duplicating entire schema definitions.

### Numerical infrastructure: fdlib/math

Describe mathematical intent and assumptions, not merely sequences of arithmetic operations.
Document equations, numerical formats, units, coordinate conventions, valid input domains,
rounding, scaling, saturation, overflow and exceptional cases as applicable.
For controllers, specify update semantics, sampling-time assumptions, state and reset behavior.
Explain numerical trade-offs and link to reference vectors or tests; distinguish analytical from measured results.
Do not imply that reusable algorithms are restricted to motor control.

### Drivers and generation: fdlib/driver

Cover the portable, vendor-agnostic public API before platform-specific implementation details.
Explain behavioral driver abstractions, platform backends and vendor HAL interaction as actually implemented.
Document the relationship between generator inputs, Jinja templates, FDGEN processing,
vendor IP/feature-set digestion and generated output; discover the real pipeline rather than assuming its order.

Where applicable, explain:
- Which files are canonical editable inputs and which are generated artifacts.
- How to regenerate, configure and verify output, using real commands.
- How device capabilities and platform differences are represented.
- Which public behaviors are portable and which are backend-specific.
- Initialization, resources, interrupts, DMA, callbacks and hardware ownership constraints.
- Supported targets and features, including limitations verified from repository evidence.

Do not duplicate vendor HAL manuals or entire device feature matrices without a concrete need.
Do not recommend hand-editing generated files when changes belong in their generator inputs.
Clearly distinguish observed platform support from planned or unverified support.

## 7. Consumer documentation

Document each consumer separately, describing only the application-specific knowledge it owns.
Link to fdlib specifications for reused infrastructure instead of rewriting them.
Library documentation must remain meaningful if neither current consumer is present.

For a consumer, document relevant:
- Application purpose, architecture, dependencies and subsystem boundaries.
- Runtime scheduling, execution contexts and resource ownership.
- Configuration, domain models, custom services and integration policies.
- How reusable library APIs are combined and what application-specific guarantees are introduced.
- Hardware mappings, application-specific protocols, numerical conventions and fault policy.
- Application build, simulation, tests and hardware verification.

ForgeDriveMC documentation may cover motor-control architecture and firmware integration.
ForgeTool documentation may cover host-side architecture, workflows and integration.
Discover each actual subsystem and its responsibilities before describing them.
Do not present application choices as intrinsic fdlib behavior or requirements.

## 8. Generation workflow

When asked to generate or update documentation:

1. Read this policy, applicable repository instructions and existing documentation.
2. Identify the requested owner and scope before exploring implementation.
3. Locate public declarations, build targets, source, schemas, generators and tests as relevant.
4. Trace behavior, boundaries, configuration, execution contexts and failure paths.
5. Reuse existing canonical pages; propose a minimal page structure and API navigation.
6. Write the documentation from evidence, distinguishing guarantees, observations and unresolved questions.
7. Add or update real relative links in the appropriate owning project's documentation index.
8. Check API names, signatures, examples, links, equations and commands against the source.
9. Review the result for duplication, consumer leakage, unsupported claims and unnecessary disclosure of internals.
10. Summarize doc changes, evidence and open questions to the requester.

Use selective exploration: do not ingest the entire monorepo to document a small independent component.
If a declaration or guarantee cannot be established, mark it as unresolved or request clarification.
Do not invent measurements, supported devices, tests, rationale, requirements or historical decisions.
A documentation-only request must not modify implementation, generators, tests or build behavior without authorization.
Do not turn documentation generation into broad code refactoring or new feature development.

## 9. Quality and maintenance

A documentation change is ready when the following relevant checks pass:

- [ ] The documented owner and dependency direction are correct.
- [ ] fdlib pages are reusable and free of consumer-specific context.
- [ ] Application additions and integration are documented with their owning consumer.
- [ ] Public API symbols and links match actual declarations.
- [ ] Non-obvious contracts and constraints are explained, not merely restated.
- [ ] Examples use actual supported APIs or are marked as pseudocode.
- [ ] Intended behavior and implementation observations are distinguishable.
- [ ] Unsupported or unknown guarantees are not presented as established facts.
- [ ] Navigation, cross-references and file links resolve.
- [ ] Repeated information links to its canonical source.
- [ ] Verification claims match available evidence; commands are reproducible where possible.
- [ ] Documentation remains focused, readable and proportionate to component complexity.

Update the owning specification when a contract changes and update navigation when pages move.
Keep significant reasons for intentional design choices in their canonical location.
Avoid stale TODO dumps, transient session notes and autogenerated inventories of private symbols.
Prefer a useful, maintained partial specification over a comprehensive but unreliable one.

**Principle:** declarations define the interface; specifications define intended semantics;
implementation demonstrates actual behavior; tests provide evidence of conformance.

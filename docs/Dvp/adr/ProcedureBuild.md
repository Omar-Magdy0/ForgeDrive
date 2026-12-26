# Build one executable per procedure

**Status** Accepted

**Scope** Dvp project commands, FDGEN output and executable selection.

## Context and constraints

Timer and Mc3p define the same procedure hooks but require different driver instances and interrupt bindings. FDGEN replaces its output directory on successful generation. Sharing that directory could put one procedure's headers beside another procedure's objects.

## Alternatives considered

An executable containing every procedure would need a way to select hooks and resolve overlapping peripheral claims at runtime. A separate build script per procedure would duplicate generation, locking and reporting.

## Decision and rationale

Select one procedure before generation. The Python project runner discovers procedure names from source filenames and selects a tree by device, procedure and build mode. It runs FDGEN and checks the manifest before CMake compiles the selected source with the shared application and transport. Each executable can therefore use the same hook names without a registration mechanism.

## Consequences and reconsideration

Changing procedures requires another executable. Board overrides and transport sources reuse the same tree for a given device, procedure and mode. Use separate build roots to retain those variants concurrently. Revisit the selection boundary if a verification scenario requires switching procedures without replacing the executable.

## Evidence and related records

See [build outputs](../Configuration.md#build-outputs), [Dvp.py](@${fdBase}$@/tools/Dvp.py), [project CMake](@${fdBase}$@/Dvp/CMakeLists.txt), the [CLI regression tests](@${fdBase}$@/tools/test_tools.py) and [FDGEN resource binding](../../fdlib/driver/adr/Generation.md).

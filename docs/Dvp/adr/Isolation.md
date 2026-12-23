# Isolate generated drivers per executable

**Status** Accepted

**Scope** Dvp generation and compilation for a single device configuration.

## Context and constraints

Each procedure exercises one selected resource. FDGEN replaces a destination tree and emits common filenames, symbols and a default `fd_drv` CMake target. Multiple invocations must coexist without sharing driver state or overwriting link maps.

## Alternatives considered

One image with runtime selection would link unrelated drivers and share initialization. Adding generated subprojects under the same target name would collide. Listing HAL, startup and driver files directly in Dvp duplicated platform knowledge and required parallel updates when driver dependencies changed. Separate top-level builds would lose a single configuration that builds all procedures.

## Decision and rationale

[Generate](@${fdBase}$@/Dvp/generate.py) one private tree per instance. Set `FD_DRIVER_TARGET` within the [procedure build function](@${fdBase}$@/Dvp/CMakeLists.txt) before adding each generated subproject. Link the resulting static library privately to its executable. The generated target owns source selection, includes, device definitions and platform link settings. Reuse the same logical name and sequence in separate link units. Use one device toolchain per build and emit per-target maps in standalone builds. Keep generation outside CMake.

## Consequences and reconsideration

Platform sources compile more than once. Existing single-library consumers retain the default target name. Check linked interrupt vectors and driver symbols when adding a backend. Revisit sharing compiled objects only if the generated configuration and compile definitions are identical.

## Evidence and related records

See [driver specialization](../../fdlib/driver/adr/Generation.md), the [build workflow](../index.md#generation-and-compilation) and [verifier tests](@${fdBase}$@/Dvp/test_verify.py).

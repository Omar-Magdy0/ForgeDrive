# Build and development commands

Use CMake 3.25 or newer, Ninja, the existing host compiler and ARM GNU toolchain,
and the repository's Python environment and dependencies (see the setup script).
Run commands from the repository root unless noted.

The CLI is a lightweight wrapper around CMake presets; it does not implement
its own compiler or build configuration. It needs only Python 3.8+ for orchestration.
ForgeDriveMC currently uses a POSIX FreeRTOS host port and POSIX protoc plugin
launchers, so Windows-native firmware/SIL support still requires porting.
Use the current supported Ubuntu environment for initial validation.

## Commands

```sh
python3 tools/fd.py list
python3 tools/fd.py build mc stm32f401xc-release
python3 tools/fd.py build mc stm32f401xc-debug
python3 tools/fd.py build mc host-debug
python3 tools/fd.py build tool debug
python3 tools/fd.py test debug
python3 tools/fd.py test debug --filter DAQ
python3 tools/fd.py test asan
```

Use `--jobs 4` on build or test to limit parallel compilation. ASan requires
a compatible host compiler. CTest fails when no tests match.

## Native CMake

Each project has its own source root and CMakePresets.json. For example:

```sh
cd ForgeDriveMC
cmake --preset stm32f401xc-release
cmake --build --preset stm32f401xc-release
# Or configure and build in one command:
cmake --workflow --preset stm32f401xc-release
```

From the test directory: `cmake --workflow --preset debug` configures, builds
and executes the host tests. Choose the corresponding configure preset in IDEs.

## Isolation

Each project uses build/<preset>/ for CMake cache, intermediate objects and
artifacts. Firmware also puts generated drivers, the generated toolchain
and application RPC/nanopb bindings inside that preset.

- Use one build directory per device, build type, and toolchain variant.
- Do not change device or compiler in an existing cache. For a new compiler
  variant add a distinct preset (local overrides in CMakeUserPresets.json).
- New devices need a compatible board/resource configuration, vendor headers,
  linker script and generator backend; a preset is not evidence of support.
- Do not run two builds of the same preset concurrently. The CLI guards
  against that, but direct CMake/IDE invocations do not use its lock.
- The shared tracked protocol bindings remain a version-controlled input.
  Follow [Code generation](CodeGeneration.md) to refresh them deliberately.
- Source edits in the same checkout are not isolated. Use a Git worktree for
  independent agent edits; do not regenerate shared files concurrently.

Expected firmware ELF is under build/<preset>/bin/; post-build .hex, .bin
and linker map outputs are normally under build/<preset>/.
Use compile_commands.json from the selected preset for clangd.
Update existing VSCode launch paths to the corresponding preset binaries
before debugging. Do not reuse the older shared build caches.

## Run visibility

Every CLI invocation of build/test records commands and working directory,
combined output and final exit code in:

```text
.fd/runs/<run-id>/output.log
.fd/runs/<run-id>/result.json
```

The CLI streams output while running. On Linux, open another terminal and use
`tail -F .fd/runs/<run-id>/output.log` for the printed run path.
On Windows PowerShell, use `Get-Content <path> -Wait`.
These files capture only executions through the CLI, not an agent's internal
reasoning or arbitrary shell activity. A terminated process may leave a lock
or incomplete record; inspect it and verify no build is active before removing
the stale lock. The locks are per checkout and per preset.

A successful build is not evidence of safe hardware operation. Flashing and
hardware actuation are outside the scope of this CLI.

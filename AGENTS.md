# Working in ForgeDrive

Start with the [architecture index](docs/Architecture.md) and [contribution workflow](CONTRIBUTING.md). Apply the [engineering rules](docs/EngineeringRules.md), [naming conventions](docs/Naming.md) and [.clang-format](.clang-format).

- Before editing, check `git status --short`, `git diff` and `git diff --cached`. Preserve staged and unstaged work. Leave staging and commits to the owner unless requested.
- Follow [Documentation.md](docs/Documentation.md) when generating or modifying documentation. Read the owning specification and [decisions](docs/Decisions/README.md) before changing interfaces or behavioral contracts. Trace the active caller, declarations, implementation and tests. Flag disagreements.
- For drivers, schemas and RPCs, read [code generation](docs/CodeGeneration.md) first. Firmware configurations generate drivers, toolchains and application bindings in their own build trees. Do not run simultaneous operations on the same preset.
- For acquisition, start with [DAQ](docs/fdlib/middleware/Daq.md). Check [firmware ownership](docs/ForgeDriveMC.md) and [desktop integration](docs/ForgeTool.md) for application behavior.
- Select checks from [verification](docs/Verification.md). Run `python3 tools/fd.py test debug` for host tests or `tools/check-generated.sh` for shared middleware bindings. Report configurations, results, design decisions and remaining gaps. Distinguish builds, simulation and hardware evidence.

## Build and verification commands

Use the [build workflow](docs/Build.md). Discover supported configurations with
`python3 tools/fd.py list`. Build with `python3 tools/fd.py build mc stm32f401xc-release`
or the appropriate preset. Use `python3 tools/fd.py test debug` for verification.
Report the exit code, selected preset and .fd/runs/<run-id>/result.json.
Do not claim successful compilation or verification without a successful command.
Do not flash or actuate connected hardware without explicit owner approval.

## Engineering tools

Use `python tools/fd.py --help` to discover available
engineering operations.

Use `python tools/fd.py list` to discover supported
build configurations.

Use `python tools/fd.py <command> --help` to discover
command-specific arguments.
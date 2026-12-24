# Working in ForgeDrive

Start with the [architecture index](docs/Architecture.md) and [contribution workflow](docs/CONTRIBUTING.md). Apply the [engineering rules](docs/EngineeringRules.md), [naming conventions](docs/Naming.md) and [.clang-format](.clang-format).

- Before editing, check `git status --short`, `git diff` and `git diff --cached`. Preserve staged and unstaged work. Leave staging and commits to the owner unless requested.
- Follow [Documentation.md](docs/Documentation.md) when generating or modifying documentation. Read the owning specification and [decisions](docs/Decisions/README.md) before changing interfaces or behavioral contracts. Trace the active caller, declarations, implementation and tests. Flag disagreements.
- For drivers, schemas and RPCs, read [code generation](docs/CodeGeneration.md) first. Firmware configurations generate drivers, toolchains and application bindings in their own build trees. Do not run simultaneous operations on the same preset.
- Before changing a driver, its build or a caller (including Dvp), read [platform ownership](docs/fdlib/driver/adr/PlatformOwnership.md). Trace missing capabilities into fdlib/driver and FDGEN. Keep shared consumer paths platform-agnostic. Apply the ADR’s [review checklist](docs/fdlib/driver/adr/PlatformOwnership.md#review-checklist) before finishing.
- **Mandatory for every task.** Follow the [missing reusable infrastructure rule](docs/EngineeringRules.md#missing-reusable-infrastructure). Discovery grants no authority to design or implement a shared primitive. Request a separate task. Use only a minimal, visibly failing integration point marked `TODO`, preferably a weak callback where appropriate. If none fits, report the blocker and request an engineering decision. Never bypass the architecture to finish a feature or make a build pass.
- For acquisition, start with [DAQ](docs/fdlib/middleware/Daq.md). Check [firmware ownership](docs/ForgeDriveMC/index.md) and [desktop integration](docs/ForgeTool/index.md) for application behavior.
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

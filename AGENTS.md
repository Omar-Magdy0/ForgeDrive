# Working in ForgeDrive

Start with the [architecture index](docs/Architecture.md) and [contribution workflow](CONTRIBUTING.md). Apply the [engineering rules](docs/EngineeringRules.md), [naming conventions](docs/Naming.md) and [.clang-format](.clang-format).

- Before editing, check `git status --short`, `git diff` and `git diff --cached`. Preserve staged and unstaged work. Leave staging and commits to the owner unless requested.
- Follow [Documentation.md](docs/Documentation.md) when generating or modifying documentation. Read the owning specification and [decisions](docs/Decisions/README.md) before changing interfaces or behavioral contracts. Trace the active caller, declarations, implementation and tests. Flag disagreements.
- For drivers, schemas and RPCs, read [code generation](docs/CodeGeneration.md) first. Firmware configurations replace a shared generated directory even with separate build trees.
- For acquisition, start with [DAQ](docs/fdlib/middleware/Daq.md). Check [firmware ownership](docs/ForgeDriveMC.md) and [desktop integration](docs/ForgeTool.md) for application behavior.
- Select checks from [verification](docs/Verification.md). Run `tools/test.sh` for host tests or `tools/check-generated.sh` for shared middleware bindings. Report configurations, results, design decisions and remaining gaps. Distinguish builds, simulation and hardware evidence.

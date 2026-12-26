# Build and development commands

Run the examples from the repository root. Use Python 3.12 or newer for firmware
generation, CMake 3.25 or newer, Ninja and the relevant host or ARM GNU compiler.
See [setup.sh](../tools/setup.sh) for system and Python dependencies on Ubuntu.
The tools use the repository's `.venv` for generation when present and otherwise
use the invoking interpreter. ForgeDriveMC generation uses a POSIX plugin launcher.
Its Host simulation also uses the POSIX FreeRTOS port.

## Project commands

Each script supports `configure`, `build` and `clean`. A build includes
configuration. Plain `clean` invokes the CMake clean target and preserves the cache.
Debug is the default. Use `--release` for Release, `-j 4` to bound compilation,
and `--dry-run` to inspect commands without acquiring locks or writing reports.

```sh
python3 tools/ForgeDriveMC.py generate --device host
python3 tools/ForgeDriveMC.py configure --device host
python3 tools/ForgeDriveMC.py build --device stm32f401xc --release
python3 tools/ForgeTool.py build
python3 tools/ForgeTool.py build --asan
python3 tools/ForgeTool.py clean
python3 tools/Dvp.py build --device host --procedure Timer
python3 tools/fd.py DvpBench build
python3 tools/fd.py DvpBench test
python3 tools/fd.py DvpBench run
python3 tools/UnitTests.py test --filter DAQ --test-jobs 2
python3 tools/UnitTests.py test --asan
python3 tools/Middleware.py
```

ForgeTool and UnitTests support `--asan` with a Debug build and a compiler
that supports AddressSanitizer. It is off by default. Use
`python3 tools/fd.py ForgeTool build --asan` to build the instrumented desktop
executable in `ForgeTool/build/asan/`. Use `clean --asan` to clean only that tree.

**`clean -a` (or `--all`) deletes entire build type directories**, including
CMake caches, generated files, downloaded dependencies and incomplete builds.
The next build starts from scratch and may need network access.

```sh
python3 tools/fd.py clean -a --dry-run
python3 tools/fd.py clean -a
python3 tools/ForgeTool.py clean -a
python3 tools/ForgeDriveMC.py clean -a --device host
python3 tools/fd.py Dvp clean --all --device host --procedure Timer --dry-run
```

The repository command covers all projects and firmware devices. The project
commands limit deletion to that project and optionally one firmware device.
Dvp also accepts a procedure filter. Omitted filters match all Dvp trees.
Missing directories are skipped. All selected trees are locked before deletion
and share one run report. Run history under `.fd/runs/` is preserved.

The host test project uses `fdlib/` as its CMake source and fetches Catch2 v3.8.1 on first use. For offline builds,
pass `--catch2-source PATH` to an existing checkout. CMake caches that path.
CTest fails on an empty selection. ASan requires a compatible Debug compiler.
The middleware command checks tracked files. Use `--write` only for a deliberate
[bindings update](CodeGeneration.md#shared-middleware-bindings).

## Repository CLI

[fd.py](../tools/fd.py) lists projects and uses each project's own command
parser. Run `fd.py PROJECT --help` to see its operations, then
`fd.py PROJECT OPERATION --help` for the arguments.

```sh
python3 tools/fd.py list
python3 tools/fd.py ForgeDriveMC --help
python3 tools/fd.py ForgeDriveMC build --help
python3 tools/fd.py ForgeDriveMC generate --device host
python3 tools/fd.py ForgeDriveMC build --device stm32f401xc --release
python3 tools/fd.py ForgeTool build
python3 tools/fd.py Dvp build --help
python3 tools/fd.py Dvp build --device stm32f401xc --procedure Mc3p --release
python3 tools/fd.py UnitTests test debug
python3 tools/fd.py middleware
python3 tools/fd.py jobs --limit 5 --json
python3 tools/fd.py logs --follow
```

Use `list --json` for project paths and operations and `jobs --json` for full run records.
New run records use the project keys shown by `list`. Older records retain their original names.
Existing commands such as `build mc stm32f401xc-release`, `build fdtool`
and `test debug` still work.

## Build trees and IDEs

| Project | Default directory |
|---|---|
| ForgeDriveMC | `ForgeDriveMC/build/<device>/<debug or release>` |
| ForgeTool | `ForgeTool/build/<debug, release or asan>` |
| DvpBench | `DvpBench/build/<debug or release>` |
| Dvp | `Dvp/build/<device>/<procedure>/<debug or release>` |
| UnitTests | `fdlib/build/<debug, release or asan>` |

Set `FD_BUILD_ROOT` to use a separate tree, for example
`FD_BUILD_ROOT="$PWD/.fd/build" python3 tools/fd.py UnitTests test debug`.
This puts each project under the chosen directory using its existing build directory key
(`fdmc`, `fdtool`, `dvp`, `test`). Keep the same setting for subsequent operations.
Use a fresh root after moving a checkout or switching compilers.

ForgeDriveMC and Dvp run generation before configuration and compilation.
CMake consumes the resulting files. Direct CMake or IDE builds reuse them,
so rerun the Python command after changing templates, schemas, device settings
or generator code.
[ForgeDriveMC](ForgeDriveMC/CodeGeneration.md) places executables under `bin/`.
[Dvp](Dvp/Configuration.md) places the procedure executable in the build tree root.

CLI locks cover a complete operation per build tree. Separate trees can build
concurrently. Shared binding writes exclude CLI builds and checks. Direct CMake
and IDE invocations bypass locking. Use separate worktrees for concurrent edits.
After abrupt termination, check the owner in `.fd/locks/` and verify that no
process is active before removing a stale lock.

## clangd compilation contexts

```sh
python3 tools/fd.py context
python3 tools/fd.py context ForgeDriveMC
python3 tools/fd.py context ForgeDriveMC --device host
python3 tools/fd.py context ForgeDriveMC --device stm32f401cc --config release
python3 tools/fd.py context test --config asan
python3 tools/fd.py context Dvp --device host --procedure Timer
```

List selections with `context` or select a project by name or build key.
A project alone selects its latest successful build or test run with a valid
database under the current build root. Explicit selectors use Debug by default
and require the project's device and procedure where applicable. Selection
reads existing files without configuring, generating or compiling.

Successful builds and test runs with a valid `compile_commands.json` select
their project automatically, including standalone project scripts. Failed runs
and rejected selections preserve the previous choices. Cleaning retains valid
choices and removes those whose databases disappeared. Removing the active
database clears the shared default.

The tooling stores selections in `.fd/contexts.json` and generates the root
`.clangd`. Each selected project overrides the active database within its
source directory. Shared fdlib sources inherit the active database. The UnitTests selection applies to `fdlib/test/`.
clangd skips background indexing under `thirdparty` and still parses included
headers. Both files are local to the checkout.

## Reports and automation

Each admitted job streams output and writes `output.log` and `result.json`
under `.fd/runs/<run-id>/`. The JSON includes configuration, commands, step
timings, status and exit code. CTest also writes `tests.xml` in JUnit format. The JSON record includes
its path and test totals under `junit` and `test_summary`.
Use `python3 tools/fd.py logs RUN_ID` for one run. Omitting the ID selects the
latest start time. An invalid invocation or lock conflict exits with code 2.
A failed command stops subsequent steps and returns its exit status.

In GitHub Actions, the CLI writes `run_id` and `run_dir` to `GITHUB_OUTPUT`.
Use one invocation per step and upload the step's directory even on failure.
Run `python3 -m unittest discover -s tools` for the tooling regression tests.

Builds and host tests do not validate physical hardware. The CLI does not flash
or actuate devices.

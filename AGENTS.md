# Working in ForgeDrive

ForgeDrive combines motor-control firmware, host simulation, shared embedded libraries and a desktop tool. Start with the [repository map](.agents/repository-map.md). Read [code generation](.agents/code-generation.md) before editing driver templates, schemas or RPCs. For acquisition work, read [DAQ decisions](.agents/daq.md).

## Choose a guide by task

- Follow [runtime paths](.agents/architecture.md) for scheduling and control flow, then [ownership](.agents/concurrency.md) for interrupts, rings and transport stalls.
- Check [numerical conventions](.agents/numerics.md) before changing fixed-point math, phase conversion or FOC axis signs.
- Use the [engineering review](.agents/engineering.md) to scope and verify a change. Consult [architecture decisions](.agents/decisions.md) for tradeoffs and reasons to revisit them.

## Before editing

- Check `git status --short`, `git diff` and `git diff --cached`. The owner often works with partially staged changes. Preserve both staged and unstaged work. Keep staging and commits under the owner's control unless requested.
- Trace the active caller, schema, implementation and relevant tests. Resolve discrepancies against the current checkout and the user's intent. Treat earlier plans and historical verification as context.
- Follow [naming conventions](docs/naming.md), [.clang-format](.clang-format) and neighboring code. Keep changes focused. Avoid reformatting unrelated code or modifying vendored dependencies as a side effect.

## Engineering priorities

1. Simplicity and correctness.
2. Low RAM consumption.
3. Deterministic processing and computational efficiency.
4. Bandwidth efficiency.

Keep shared logic in ordinary source files. Put declarations in headers and template definitions in included implementation headers where practical. Favor the existing ETL containers, atomic guards, ring reservations and ABF interfaces. Keep embedded hot paths bounded. Justify new allocations, intermediate buffers, queues or platform-specific implementations.

## Build and verify

Use the relevant project directory. There is no root CMake project. Run [tools/test.sh](tools/test.sh) from the repository root for the Debug host suite. Pass CTest options such as `tools/test.sh -R DAQ` to filter it. The script fails on an empty selection.

Run [tools/check-generated.sh](tools/check-generated.sh) to compare all ten shared middleware bindings byte for byte in a temporary directory. It prefers the repository venv for nanopb. Generator version differences can cause mismatches. Driver bindings and application RPC headers have [separate generation steps](.agents/code-generation.md).

The equivalent manual host test workflow is

```sh
mkdir -p test/build
(cd test/build && cmake .. -DCMAKE_BUILD_TYPE=Debug && make && ctest --output-on-failure)
```

Use `ctest --test-dir test/build -R DAQ --output-on-failure` for focused runs. Catch2 is fetched on first configuration. Inspect the first compiler diagnostic when a missing include causes cascading errors.

For application builds, choose the affected target. Check the existing CMake cache before reusing a build tree.

```sh
cmake -S ForgeTool -B ForgeTool/build
cmake --build ForgeTool/build --parallel
```

```sh
cmake -S ForgeDriveMC -B ForgeDriveMC/build-host -DDEVICE=host
cmake --build ForgeDriveMC/build-host --parallel
```

**Firmware configuration replaces a shared generated source directory.** Read the [target switching notes](.agents/code-generation.md) before changing devices. A host build and a cross-build in separate build directories still share generated sources in one checkout.

## Handoff

Report the specific builds and tests run, remaining gaps, and consequential design decisions. Distinguish compilation, simulation, a visual smoke check and physical hardware measurements. For protocol changes, document compatibility, recovery behavior and any changes to memory use. Keep the [project docs](docs/) and relevant notes in `.agents/` aligned with intentional architectural changes.

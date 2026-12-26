# Verification

Choose evidence for the claim being made. A successful build establishes compilation and linkage for one configuration. Functional tests exercise specific behaviors. Numerical checks compare values with a reference. Software-in-the-loop (SIL) exercises a model. Hardware measurements apply to the tested board and conditions.

## Choose checks by change

| Change | First check | Additional evidence |
|---|---|---|
| Documentation | Resolve relative paths and anchors, compare claims with headers and schemas | Compile examples where practical. Flag disagreements. |
| Core containers or atomics | Run host tests including wrap, full/empty and native/fallback paths | Exercise relevant interleavings and verify target-specific interrupt behavior separately. |
| Protocol, RPC or generation | Regenerate affected outputs using the [workflow](CodeGeneration.md), inspect the diff and build consumers | Exercise valid and invalid dispatch, old/new peers, recovery and side effects. A binding comparison cannot test handlers. |
| DAQ or framing | Run DAQ and ABF cases, compare encoded bytes and decoded samples | Test truncated input, malformed padding, wrap, lost frames, raw fallback, sync, stalls and resumed partial writes. See [DAQ](fdlib/middleware/Daq.md). |
| Numerical algorithm | Compare against independent reference values with documented units and tolerance | Exercise boundary values, negative rounding, wrap, saturation, intermediate overflow and state reset. Check target differences. |
| Application or driver | Compile affected host and target configurations | Trace runtime behavior in SIL where modeled. Validate hardware-specific effects on the actual target. |
| Performance or memory | Establish a baseline on the same configuration | Compare worst observed latency, linked sizes, stack use, throughput and losses under comparable load. |

## Existing host infrastructure

Run from the repository root. [Test CMake](../fdlib/CMakeLists.txt) fetches Catch2 v3.8.1 on first configuration and registers discovered cases with CTest. [UnitTests.py](../tools/UnitTests.py) defaults to Debug and supports CTest name filters. Inspect the cache before reuse. An empty selection fails.

```sh
python3 tools/fd.py UnitTests test debug
python3 tools/fd.py UnitTests test debug --filter '^RPC '
python3 tools/fd.py UnitTests test debug --filter DAQ
ctest --test-dir fdlib/build/debug -N
python3 tools/fd.py middleware
```

- [Ring and atomic cases](../fdlib/test/fd/) build as ring_tests, atomic_tests and atomic_fallback_tests. The last forces the fallback macros.
- [Middleware cases](../fdlib/test/middleware/) build as abf_tests, rpc_tests and daq_tests. The [RPC suite](fdlib/middleware/Rpc.md#verification) exercises nanopb dispatch with test handlers and generated method traits. DAQ includes the host driver, production decoder, nanopb and desktop receiver. This exercises integration in process without a live device connection.
- [Binding comparison](../tools/Middleware.py) regenerates ten shared files in a temporary directory and compares bytes. Check generator versions on mismatch. It excludes configured drivers and application registries.

For AddressSanitizer on a compatible host compiler, use the existing test option in a separate build tree.

```sh
cmake -S fdlib -B fdlib/build/asan -DCMAKE_BUILD_TYPE=Debug -DFD_TEST_ASAN=ON
cmake --build fdlib/build/asan --parallel
ctest --test-dir fdlib/build/asan --output-on-failure
```

ASan checks instrumented memory accesses on exercised paths. It cannot establish race freedom or timing. Test CMake requests compile_commands.json for supporting generators. Static analysis using that database, additional sanitizers and automated performance thresholds are recommendations. No such gate is assumed here.

## Existing application builds

Review [setup](../tools/setup.sh) for prerequisites and [Build](Build.md) for
the supported configurations. Use the build CLI for persistent logs and exit codes.

```sh
python3 tools/fd.py ForgeTool build
python3 tools/fd.py ForgeDriveMC build --device host
python3 tools/fd.py ForgeDriveMC build --device stm32f401xc --release
python3 tools/fd.py Dvp build --device host --procedure Timer
python3 tools/fd.py DvpBench test
python3 tools/fd.py Dvp build --device stm32f401xc --procedure Mc3p --release
```

Each firmware configuration uses an independent cache and generated drivers.
Do not run simultaneous builds of the same build tree.
For [Dvp](Dvp/index.md), run the selected procedure and check the
[command and result sequence](Dvp/Protocol.md) separately from the build.
[DvpBench](DvpBench/index.md) tests exercise the session with simulated lines. Run the Host walkthrough to check TCP and JUnit collection.

## Scenario and measurement guidance

The following are verification methods. The host test command does not run these scenarios automatically.

- **Regression**. Capture the smallest reproducer, expected result and prior failure. Run a targeted case and the relevant wider suite. Preserve inputs or a deterministic seed.
- **Numerics**. Use exact comparisons for specified bit patterns. For approximate calculations choose an error bound in physical units or least significant bits before testing. Include reference assumptions and report the largest observed error. See [control conventions](ControlNumerics.md).
- **SIL**. Record model parameters, configuration, initial state and stimulus. Compare state transitions and changing signals with expected traces. Exercise faults and transport stalls. Host scheduling and simulated peripherals limit conclusions about the target.
- **Target**. Record board revision, device, toolchain, build flags and firmware revision. Use an approved board-specific procedure. Check actual peripheral mapping, interrupt timing, fault response and recovery as applicable. Report instrumentation and observed extrema. A measured maximum alone does not prove a worst-case bound.
- **Resources**. Compare equivalent linked images or maps. Include static data, per-instance storage, scratch space and stack separately. For throughput record input rate, duration, output bytes, occupancy and drops. Keep estimates separate from measurements.

Report each check with its command or procedure, configuration, expected and actual outcome, failures and skipped coverage. Extend this page when reproducible debug, benchmark or board procedures become available.

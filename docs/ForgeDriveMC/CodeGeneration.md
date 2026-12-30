# ForgeDriveMC code generation

[ForgeDriveMC.py](@${fdBase}$@/tools/ForgeDriveMC.py) generates drivers and application bindings before CMake configuration. Both `configure` and `build` include this step. To inspect the outputs without compiling, run the following from the repository root.

```sh
python3 tools/fd.py ForgeDriveMC generate --device host
```

## Build outputs and target selection

The default build directory is `ForgeDriveMC/build/<device>/<mode>/`. The command above selects `host/debug`. Each device and mode has its own generated files and CMake cache. See [build trees](../Build.md#build-trees-and-ides) for custom roots and compiler changes.

| Directory within the build tree | Inputs and contents |
|---|---|
| `FdDrv/` | [FdDrvCfg.py](@${fdBase}$@/ForgeDriveMC/FdDrvCfg.py) and the selected device determine the driver sources, device configuration and toolchain. |
| `Fdmc/` | [Fdmc.proto](@${fdBase}$@/ForgeDriveMC/Fdmc/Fdmc.proto) and its imports produce `Fdmc.npb.c`, `Fdmc.npb.h` and `Fdmc.rpc.h`. The firmware generator also writes `Fdmc.cmake` with the selected position source and paths to the generated nanopb source, headers and descriptor. |

FDGEN loads the board file directly and calls `drvCfg(ctx)` once. The function reads the target’s position source from `firmwareConfig` and combines the selected Host or STM32 binding from `positionInputs` with the common driver configuration. The [position source](PosDriver.md) selects one physical binding or omits both for OpenLoop and Host-only Model. Direct FDGEN invocation selects the same bindings. The function records the position in `configExports.position` in `.fd_manifest`, which the firmware generator uses to write `Fdmc.cmake`.

The CLI stages both generators in a temporary directory. It rejects driver manifest errors even when the generator exits successfully and preserves timestamps on identical outputs. Check the device and diagnostics in the run log. Use separate trees for different devices, compilers and build modes. Run one operation at a time per tree.

To inspect only the host drivers in isolation, use a disposable destination as described in [driver specialization](../CodeGeneration.md#driver-specialization).

```sh
out="$(mktemp -d)"
.venv/bin/python fdlib/driver/Gen/Gen.py ForgeDriveMC/FdDrvCfg.py -d host -o "$out"
ls -a "$out"
```

## RPC registry and test fixtures

For a shared schema change, update the [shared bindings](../CodeGeneration.md#shared-middleware-bindings) first. For an application-only change, regenerate the selected firmware configuration directly.

The CLI configures the plugin’s Python interpreter, copies `Fdrpc_pb2.py` beside the temporary plugin and runs `protoc` with nanopb and FDRPC. Keep the `Daq.proto` and `FdDev.proto` imports in `Fdmc.proto`. Although `protoc` can report them as unused, the [registry generator](../CodeGeneration.md#rpc-registries) collects their service methods. The generated `Fdmc.desc` includes both services and their dependencies. The generator computes the canonical descriptor CRC in `Fdmc::SchemaFingerprint`. Firmware advertises that value and product `Fdmc` through [FdDev](../fdlib/middleware/FdDev.md). Rebuilding regenerates both artifacts from the application schema. Check the generated traits and sizes against the callbacks in [FdmcRpcDef.cpp](@${fdBase}$@/ForgeDriveMC/PmsmControl/FdmcRpcDef.cpp).

[Firmware CMake](@${fdBase}$@/ForgeDriveMC/CMakeLists.txt) consumes the build-tree outputs. The [host RPC suite](@${fdBase}$@/fdlib/test/middleware/test_rpc.cpp) includes the tracked registry header from `ForgeDriveMC/Fdmc/`. Generating firmware leaves those tracked copies unchanged. Compare all three files after generation, adjusting the path for a different build tree.

```sh
generated=ForgeDriveMC/build/host/debug/Fdmc
for file in Fdmc.npb.c Fdmc.npb.h Fdmc.rpc.h; do
  diff -u "ForgeDriveMC/Fdmc/$file" "$generated/$file"
done
```

For intended changes, refresh the tracked copies from the generated files and review the diff before running [host tests](../Verification.md). Rebuild affected peers and exercise the firmware handlers, including invalid requests and their side effects.

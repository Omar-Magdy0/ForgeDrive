# Code generation

ForgeDrive has three generation paths. Run commands from the repository root. The [build tools](Build.md) select the Python environment. [setup.sh](../tools/setup.sh) lists the dependencies, including Jinja2, nanopb, protobuf and the system protobuf compiler. Quote paths because the workspace may contain spaces.

## 1. fdlib drivers

[generate.py](../fdlib/driver/gen/generate.py) is the Python driver generator. [ForgeDriveMC.py](../tools/ForgeDriveMC.py) runs it before CMake configuration with [fd_driver_conf.py](../ForgeDriveMC/fd_driver_conf.py), a device and an output directory.

- Edit shared templates in `fdlib/driver/` and target implementations in `fdlib/driver/host/` or `fdlib/driver/stm32/`. Some files with C or C++ extensions contain Jinja directives.
- Inspect `gen/device.py` and `gen/gen.py` under the selected platform for device metadata and file selection. Check generated output when adding a template.
- The generator renders into a temporary directory and replaces the contents of the destination on success. **Use a dedicated disposable output directory.** Never point it at a source tree, the repository root or a directory containing unrelated files.

To inspect generated host files without changing the active firmware target:

```sh
out="$(mktemp -d)"
.venv/bin/python fdlib/driver/gen/generate.py ForgeDriveMC/fd_driver_conf.py -d host -o "$out"
ls "$out"
```

See the [driver pipeline](fdlib/driver/Driver.md#driver-specialization) and [configuration decision](Decisions/001-Generation.md).

### Switching targets

The firmware CLI writes drivers, toolchain and device configuration into
`ForgeDriveMC/build/<device>/<mode>/fd_driver_gen/`. Each configuration has independent
generated sources and a CMake cache. Never change DEVICE or compiler within an
existing binary directory. Use separate directories for targets and build types.
See the [build workflow](Build.md).

The CLI runs both generators in a temporary directory and rejects driver
manifest errors even if the generator exits successfully. It preserves timestamps
on identical generated files. Check the generator's diagnostics and selected
device in the run log.
Do not run two operations on the same build tree simultaneously.

## 2. Shared middleware bindings

The shared middleware entry point is [middleware.py](../tools/middleware.py). It invokes `protoc` for [Fdrpc.proto](../fdlib/middleware/Fdrpc/Fdrpc.proto) and [Daq.proto](../fdlib/middleware/Daq/Daq.proto). Check [Daq.options](../fdlib/middleware/Daq/Daq.options) for nanopb storage limits.

```sh
python3 tools/fd.py mwgen --write
git diff -- fdlib/middleware/generated
```

This produces nanopb C (`.npb.c`, `.npb.h`), C++ protobuf (`.pb.cc`, `.pb.h`) and Python (`_pb2.py`) bindings. Keep tracked generated artifacts consistent with their inputs. Review changes for tool-version churn. Preserve existing protobuf field numbers, enum values, RPC IDs and defaults unless deliberately migrating the protocol.

## 3. Application middleware and RPC registry

The Python middleware plugin is [protoc-gen-fdrpc.py](../fdlib/middleware/Fdrpc/protoc-gen-fdrpc.py). [ForgeDriveMC.py](../tools/ForgeDriveMC.py) configures its interpreter, copies `Fdrpc_pb2.py` into a temporary directory and runs the plugin alongside nanopb on [Fdmc.proto](../ForgeDriveMC/Fdmc/Fdmc.proto). Imported services contribute to the registry. Firmware outputs live in `ForgeDriveMC/build/<device>/<mode>/fdmc_generated/`. The tracked copies in `ForgeDriveMC/Fdmc/` remain the test fixtures consumed by host unit tests.

After a shared service change, run step 2 first, then reconfigure firmware for the intended target. For an application-only RPC change, reconfigure firmware directly. Check the generated method traits, registry entries and maximum sizes. Implement callbacks in [FdmcRpcDef.cpp](@${fdBase}$@/ForgeDriveMC/PmsmControl/FdmcRpcDef.cpp) using the existing macros. When intentionally changing schemas, compare the freshly generated `Fdmc.npb.c`,
`Fdmc.npb.h` and `Fdmc.rpc.h` against the tracked copies in
`ForgeDriveMC/Fdmc/`. Refresh those copies deliberately and review the diff
before running host tests. Do not refresh shared bindings while other
builds/tests are reading them. Rebuild affected consumers and run the
[host tests](Verification.md).

A successful protobuf generation alone does not verify a handler. Exercise dispatch with valid and invalid arguments and check the response and side effects.

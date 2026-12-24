# Code generation

Choose the generator by the input that changed. Run commands from the repository root. See [build prerequisites](Build.md) for Python, Jinja2, nanopb and protobuf tools.

| Input | Output | Owner |
|---|---|---|
| Driver templates, device metadata and a hardware configuration | [Specialized drivers](#driver-specialization) | The application selects the device and output directory. |
| Shared protobuf schemas and nanopb options | [Language bindings](#shared-middleware-bindings) | Shared middleware maintains the tracked files. |
| A service schema and its imports | [RPC registry](#rpc-registries) | The service provider selects methods and supplies callbacks. |

## Driver specialization

Follow the [platform ownership decision](fdlib/driver/adr/PlatformOwnership.md) when a driver capability is missing or a build needs platform-specific bindings.

[generate.py](@${fdBase}$@/fdlib/driver/gen/generate.py) takes a Python configuration, a device and an output directory. Edit shared templates in `fdlib/driver/` and backend implementations in `fdlib/driver/host/` or `fdlib/driver/stm32/`. Some C and C++ files contain Jinja directives. The backend’s `gen/device.py` describes device resources and `gen/gen.py` selects files to render.

**Use a dedicated disposable output directory.** After rendering succeeds the generator replaces the destination contents. Keep source files and unrelated artifacts outside that directory.

Inspect the selected device, emitted files and the `error` and `warning` arrays in `.fd_manifest`. A successful process exit can coexist with configuration errors. See the [driver pipeline](fdlib/driver/index.md#driver-specialization) and [resource binding decision](fdlib/driver/adr/Generation.md).

The generated Host and STM32F4 CMake projects default to a static library named `fd_drv`. To link independent configurations in one build, set `FD_DRIVER_TARGET` to a unique name in the scope that calls `add_subdirectory` for each generated tree. Link that target to inherit its headers, compile definitions and dependencies. See [Host timing](fdlib/driver/Host/Host.md#drv) and [standalone STM32 startup](fdlib/driver/STM32/STM32.md#drv) for optional `drv` configuration keys.

## Shared middleware bindings

[middleware.py](@${fdBase}$@/tools/middleware.py) invokes `protoc` for [Fdrpc.proto](@${fdBase}$@/fdlib/middleware/Fdrpc/Fdrpc.proto) and [Daq.proto](@${fdBase}$@/fdlib/middleware/Daq/Daq.proto). Check [Daq.options](@${fdBase}$@/fdlib/middleware/Daq/Daq.options) for nanopb storage limits. Each schema produces nanopb C (`.npb.c`, `.npb.h`), C++ protobuf (`.pb.cc`, `.pb.h`) and Python (`_pb2.py`) bindings.

Check the tracked files by regenerating them in a temporary directory and comparing bytes.

```sh
python3 tools/fd.py middleware
```

For an intentional update, wait until builds and tests have finished reading the shared files. Regenerate and review the diff for unexpected toolchain changes.

```sh
python3 tools/fd.py middleware --write
git diff -- fdlib/middleware/generated
```

Preserve field numbers, enum values, RPC IDs and defaults unless deliberately migrating the protocol. Regenerate dependent registries after updating shared bindings and rebuild affected consumers.

## RPC registries

The [FDRPC plugin](@${fdBase}$@/fdlib/middleware/Fdrpc/protoc-gen-fdrpc.py) reads method IDs using the generated `Fdrpc_pb2.py` module. Run it alongside nanopb for the service schema. Services from imported schemas also contribute methods, even when the importing file uses none of their message types directly.

Inspect the generated `.rpc.h` for method IDs, argument and result types, registry entries and maximum sizes. Follow the [RPC contract](fdlib/middleware/Rpc.md#generate-a-registry) to implement callbacks. The shared binding check excludes service registries. [Verify dispatch](fdlib/middleware/Rpc.md#verification) with valid and invalid requests and check both the reply and handler side effects.

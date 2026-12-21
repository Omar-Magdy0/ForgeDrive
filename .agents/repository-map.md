# Repository map

Paths are relative to the repository root. [AGENTS.md](../AGENTS.md) covers workflow and priorities.

| Area | Start here | Responsibility |
|---|---|---|
| Project overview | [README](../README.md), [setup](../setup.sh) | Architecture, platform prerequisites and development environment. Review setup before running it because it installs system packages. |
| Motor-control application | [ForgeDriveMC](../ForgeDriveMC/), [Sys.cpp](../ForgeDriveMC/PmsmControl/Sys.cpp) | Entry point, startup, FreeRTOS tasks, interrupt callbacks and the communication loop. |
| Control algorithms | [PmsmControl](../ForgeDriveMC/PmsmControl/) | Core control, API, FOC, self-commissioning, state and configuration. Position drivers live in `ForgeDriveMC/PosDriver/`. |
| Firmware RPC | [Fdmc.proto](../ForgeDriveMC/Fdmc/Fdmc.proto), [FdmcRpcDef.cpp](../ForgeDriveMC/PmsmControl/FdmcRpcDef.cpp) | Service declarations and application callbacks. The generated registry connects them. |
| Target configuration | [fd_driver_conf.py](../ForgeDriveMC/fd_driver_conf.py), [platform](../ForgeDriveMC/platform/) | Peripheral configuration and application-specific host or STM32 integration. |
| Driver generation | [fdlib/driver](../fdlib/driver/) | Common interfaces, Jinja templates, generator, host SIL and STM32 implementations. See [generation workflow](code-generation.md). |
| Portable utilities | [fdlib/fd](../fdlib/fd/), [math](../fdlib/math/) | Atomic abstractions, C/C++ rings, fixed-point math, lookup tables and control functions. |
| Transport | [Abf.h](../fdlib/middleware/Abf.h), [Abf.c](../fdlib/middleware/Abf.c) | Incremental framing, in-place encoding and header CRC. |
| Shared services | [Fdrpc](../fdlib/middleware/Fdrpc/), [Daq](../fdlib/middleware/Daq/) | RPC dispatch, protobuf schemas, DAQ registry, encoding, packing and decoding. |
| Desktop | [ForgeTool](../ForgeTool/), [Fdmc](../ForgeTool/Fdmc/) | ImGui application, TCP/USB connections, launchable windows, ABF dispatch and discovery logic. |
| Host tests | [test/CMakeLists.txt](../test/CMakeLists.txt) | Catch2 target definitions, driver shim, ring, ABF and DAQ tests. Check the target source list to see which files run. |
| Separate application | [EcoJM](../EcoJM/) | Independent CMake project with its own platform and startup files. |
| Dependencies | [thirdparty](../thirdparty/), [licensing](../docs/licensing.md) | Vendored libraries, assets and licensing guidance. |

## Trace a change

- **Peripheral** — Start at the application configuration, follow the driver generator into the selected platform templates, then find the application callback. Inspect generated files to confirm substitutions.
- **RPC** — Follow the service schema through nanopb and the FDRPC registry to `FdmcRpcDef.cpp`. Check both request and response types. The desktop RPC tool loads descriptors from schema files.
- **Sample** — Follow the sampling callbacks in `Sys.cpp` through the codecs in `Sys.h`, the communication task and `AbfTx.h`. On the receiving side, see [DAQ decisions](daq.md) for the current GUI boundary.
- **Concurrency** — Check [Atomic.h](../fdlib/fd/Atomic.h), [host Drv.cpp](../fdlib/driver/host/Drv.cpp) and [STM32 Drv.c](../fdlib/driver/stm32/Drv.c). Host atomic sections share a recursive mutex initialized on first use. STM32 restores the prior interrupt mask. Preserve nested guard behavior on both targets.

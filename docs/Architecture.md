# ForgeDrive architecture and documentation

This page is the repository index. Start with the owner of the behavior you want to change.

| Owner | Responsibility and entry points |
|---|---|
| [fdlib](fdlib/index.md) | Independent embedded infrastructure. Core primitives, numerical algorithms, middleware and generated drivers can be used separately. |
| [ForgeDriveMC](ForgeDriveMC/index.md) | Motor-control application, device configuration, real-time scheduling, host simulation and service handlers. See [control numerics](ControlNumerics.md). |
| [ForgeTool](ForgeTool/index.md) | Desktop connections, RPC inspection and reception of device data. |
| [Dvp](Dvp/index.md) | Independent driver verification executables, procedure configuration, commands and results. |
| [DvpBench](DvpBench/index.md) | Desktop DVP coordination, comparison and JUnit reporting. |
| [EcoJM](../EcoJM/CMakeLists.txt) | Separate application with its own startup and platform selection. Inspect its build independently of ForgeDriveMC. |
| [Host verification](Verification.md) | Independent test project and checks for shared components and integration boundaries. |
| [Generation](CodeGeneration.md) | Driver specialization, shared bindings and application RPC registries. |
| [Third-party code](../thirdparty/) | External dependencies and assets. Consult [licensing](Licensing.md) before changing or redistributing them. |

| Engineering task | Read |
|---|---|
| Prepare a change | [Contributing](CONTRIBUTING.md), [engineering rules](EngineeringRules.md), [naming](Naming.md) |
| Resolve a contract or document an interface | [Documentation policy](Documentation.md), then the owning component above |
| Understand or revisit a trade-off | [Decision records](Decisions/README.md) |

## Dependency direction

Applications select library components. fdlib owns their portable interfaces and must remain independent of application configuration, service registries, scheduling, channel lists and user interfaces. A generator reading a supplied configuration specializes a build without introducing an application dependency into the library. The test project can combine multiple owners to verify an interaction.

- [The firmware CLI](../tools/ForgeDriveMC.py) supplies a device and configuration to the driver generator. The selected backend and [platform glue](../ForgeDriveMC/platform/) connect shared code to host simulation or target peripherals. Backend capabilities, interrupt behavior and timing differ.
- [Desktop CMake](../ForgeTool/CMakeLists.txt) selects shared middleware alongside desktop libraries. It has its own executable and lifecycle. The two applications interoperate through service schemas and framed bytes.
- [Dvp](Dvp/Configuration.md) selects one procedure and one communication backend per build. It exercises generated driver APIs and exchanges [ASCII lines](Dvp/Protocol.md) directly over the transport.
- [Test CMake](../fdlib/CMakeLists.txt) builds selected sources with host dependencies. Test includes and shims do not establish a production dependency.

## From schema to runtime

Shared schemas generate language bindings. A service application additionally generates its dispatch registry and supplies handlers. At runtime a transport carries [ABF](fdlib/middleware/Abf.md) frames. The service ID selects the payload protocol. [RPC](fdlib/middleware/Rpc.md) handles requests and replies, including discovery. [DAQ](fdlib/middleware/Daq.md) carries synchronized samples separately. Each application owns routing, buffering and recovery at its transport boundary. Compiling a decoder alone does not connect it to a live stream.

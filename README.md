# ForgeDrive

**An open, modular software foundation for electric drives and embedded control.**

ForgeDrive brings together motor-control firmware, portable driver generation, reusable embedded libraries, and desktop tools for working with ForgeDrive devices. The project aims to make drive development easier to understand, adapt, simulate, and extend across hardware platforms.

> “Engineering should be understandable, modular, and reusable.”

[Architecture and documentation](docs/Architecture.md) · [Contributing](CONTRIBUTING.md)

## Vision

ForgeDrive software is one half of a wider hardware and software ecosystem. Its purpose is to turn sound control and embedded engineering ideas into software that can be understood, tested, reused, and adapted to real drive hardware. Simulation, documentation, and practical hardware work belong in the same development loop.

The companion [ForgeDriveHW project](https://github.com/Omar-Magdy0/ForgeDriveHW) focuses on the physical designs: power electronics, boards, interfaces, manufacturing, and hardware validation. This repository focuses on firmware, control software, portable drivers, simulation, and desktop tooling. Together, the projects support development from circuit and board design through firmware integration and system validation.

## Principles

- **Modular by design:** give subsystems clear responsibilities and interfaces so they can be understood, tested, and reused.
- **Portable where it matters:** keep control and application logic separable from target-specific hardware details.
- **Deterministic and debuggable:** make timing, data flow, configuration, and behavior visible to developers.
- **Simulation in the development loop:** use the Host SIL platform to exercise software before and alongside hardware bring-up.
- **Document the reasoning:** explain design choices, trade-offs, configuration, and validation—not only how to build.
- **Improve through collaboration:** welcome review, experimentation, platform support, and contributions from the community.

## The ForgeDrive ecosystem

| Project | Focus |
| --- | --- |
| [ForgeDriveHW](https://github.com/Omar-Magdy0/ForgeDriveHW) | Hardware-oriented designs and documentation: power stages, PCBs, electrical interfaces, manufacturing, and validation. |
| **ForgeDrive software** | Software-oriented development: motor-control firmware, generated drivers, shared libraries, Host SIL, and desktop tooling. |

The two repositories are developed as companion projects. Hardware documentation should point here for firmware and software tooling; software documentation should point to ForgeDriveHW for board designs, electrical details, and hardware bring-up information.

This repository is open to contributions, ideas, bug reports, and platform ports.

## Project areas

| Directory | What it contains |
| --- | --- |
| [`ForgeDriveMC/`](ForgeDriveMC/) | Motor-control firmware, including PMSM control, platform integration, and target configuration. Supported platforms include STM32 targets and a native **Host** build for Software-in-the-Loop (SIL) simulation. |
| [`ForgeTool/`](ForgeTool/) | Desktop application for communicating with and inspecting ForgeDrive devices. |
| [`fdlib/`](fdlib/) | Reusable middleware, core utilities, math, data structures and portable driver interfaces. |
| [`test/`](test/) | Unit tests for selected `fdlib` components and middleware. |
| [`thirdparty/`](thirdparty/) | Third-party libraries and assets used by the firmware, desktop tool, and tests. Each component retains its own license and notices. |
| [`docs/`](docs/Architecture.md) | Project and platform documentation. |
| [`setup.sh`](setup.sh) | Ubuntu/Debian environment setup for the toolchains and dependencies used in this repository. |

## A portable, generated driver layer

The driver layer in `fdlib/driver` is designed to separate reusable driver interfaces from target-specific hardware implementation. It builds on vendor HALs and CMSIS where appropriate, and uses Python with Jinja2 templates to generate device-specific driver code from a configuration.

For the motor-control firmware, [`ForgeDriveMC/fd_driver_conf.py`](ForgeDriveMC/fd_driver_conf.py) describes configured peripherals and resources. During CMake configuration, the driver generator uses this configuration and the selected device to produce the driver files consumed by the build. This keeps hardware mappings explicit while allowing the same higher-level code to work with different targets and host simulation.

The current firmware build defaults to `STM32F401xC`. Supported device names and platform details are determined by the generator and platform files under `fdlib/driver`.

The **Host** platform builds the control application for the development computer and connects it to the SIL platform implementation. Select it with `-DDEVICE=host`:

```bash
cmake -S ForgeDriveMC -B ForgeDriveMC/build-host -DDEVICE=host
cmake --build ForgeDriveMC/build-host --parallel
```

Use the Host build to develop and exercise control logic in simulation without an STM32 target. It does not replace validation on the intended hardware.

When moving from SIL to a physical drive, use the companion [ForgeDriveHW repository](https://github.com/Omar-Magdy0/ForgeDriveHW) for board documentation, electrical interfaces, manufacturing notes, and hardware bring-up information.

## Getting started

### Install development dependencies

On Ubuntu or Debian, run:

```bash
./setup.sh
source venv/bin/activate
```

The script installs system packages, the ARM embedded toolchain, and Python packages used for code generation and protocol tools. It uses `sudo` for system package installation.

### Build the desktop tool

```bash
cmake -S ForgeTool -B ForgeTool/build
cmake --build ForgeTool/build --parallel
```

The executable is placed at `ForgeTool/build/ForgeTool`. The desktop build uses CMake, a C++23 compiler, OpenGL, GLFW, libusb, Protobuf, and the Asio headers.

### Build motor-control firmware

Activate the environment created by `setup.sh`, then configure and build:

```bash
source venv/bin/activate
cmake -S ForgeDriveMC -B ForgeDriveMC/build
cmake --build ForgeDriveMC/build --parallel
```

The default device is set in `ForgeDriveMC/CMakeLists.txt`. To select another supported target, pass it at configure time, for example:

```bash
cmake -S ForgeDriveMC -B ForgeDriveMC/build -DDEVICE=STM32F401xC
```

Review [target switching](docs/CodeGeneration.md#switching-targets) before changing devices. The build generates configured drivers and protocol sources as part of the CMake configure step. Review the target configuration and generated output before flashing firmware to hardware.

### Build and run unit tests

```bash
cmake -S test -B test/build
cmake --build test/build --parallel
ctest --test-dir test/build --output-on-failure
```

The test project uses Catch2 through CMake FetchContent, so its initial configure may need network access to retrieve Catch2.

## Contributing

Follow the [contribution workflow](CONTRIBUTING.md). You can help by reporting issues, improving documentation, adding tests, refining the driver generator, or contributing support for additional platforms and devices.

When opening a change, please include enough context to explain the problem or use case, keep changes focused, and describe how you verified them. For hardware-dependent changes, note the target board and the checks performed on real hardware or in simulation. Please preserve third-party license and attribution notices when modifying vendored code.

## Acknowledgements

ForgeDrive builds on the work of many open-source projects. Special thanks to:

- [ETL — Embedded Template Library](https://github.com/ETLCPP/etl)
- [Protocol Buffers](https://github.com/protocolbuffers/protobuf) and [nanopb](https://github.com/nanopb/nanopb)
- [Dear ImGui](https://github.com/ocornut/imgui) and [ImPlot](https://github.com/epezent/implot)

The repository also includes and uses projects such as FreeRTOS, CMSIS, CMSIS-DSP, Catch2, and other libraries and assets. See the relevant directories under [`thirdparty/`](thirdparty/) for their source files, license texts, and attribution details.

## Contact

- **Project maintainer:** Omar Magdy
- **Email:** omar.magdy.om.om@gmail.com

## License

ForgeDrive's original project code is offered under a **dual licensing** model:

- Open-source projects may use, modify, and distribute the covered ForgeDrive code under **GNU GPLv3-only**, subject to its terms. See [`LICENSES/GPL-3.0-only.txt`](LICENSES/GPL-3.0-only.txt).
- Closed-source products and other uses that cannot comply with GPLv3 require a separate written commercial license. See [`docs/Licensing.md`](docs/Licensing.md) for the scope and contact details.

This project license does not replace or relicense third-party components. Code and assets under [`thirdparty/`](thirdparty/) retain their own licenses and notices; review them individually. Generated output may include or depend on third-party code, so check the relevant notices and license terms when distributing a build.

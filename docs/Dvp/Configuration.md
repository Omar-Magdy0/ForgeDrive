# Dvp build and configuration

[tools/Dvp.py](@${fdBase}$@/tools/Dvp.py) supplies the same operations directly and through the [repository CLI](../Build.md#repository-cli). Run from the repository root. Use `--help` to see the procedure names discovered from the source tree.

```sh
python3 tools/fd.py Dvp build --help
python3 tools/fd.py Dvp generate --device host --procedure Mc3p
python3 tools/fd.py Dvp build --device stm32f401xc --procedure Mc3p --release
python3 tools/fd.py Dvp clean --all --device host --procedure Timer --dry-run
```

Both `configure` and `build` run [driver generation](../CodeGeneration.md#driver-specialization) first. Inspect `FdDrv/.fd_manifest` in the selected build tree for device metadata, generated files and diagnostics. Manifest errors stop the operation before CMake. Use the Python command again after changing configuration or templates.

## Build outputs

See the decisions on [one executable per procedure](adr/ProcedureBuild.md) and [platform integration](adr/PlatformIntegration.md) for how the build separates generated and application sources.

The default tree is `Dvp/build/<device>/<procedure>/<mode>/`. Debug is the default. With `FD_BUILD_ROOT` set, the tree starts at `$FD_BUILD_ROOT/dvp/`. Configuration and transport overrides reuse the selected tree. Use separate roots to keep variants side by side.

| Platform | Driver defaults and build inputs | Output in the build tree |
|---|---|---|
| Host | [Defaults](@${fdBase}$@/Dvp/platform/host/FdDrvCfg.py) and [platform.cmake](@${fdBase}$@/Dvp/platform/host/platform.cmake) | Native executable, for example `dvp_Timer` |
| STM32 | [Defaults](@${fdBase}$@/Dvp/platform/stm32/FdDrvCfg.py) and [platform.cmake](@${fdBase}$@/Dvp/platform/stm32/platform.cmake) | ELF and raw binary, for example `dvp_Mc3p.elf` and `dvp_Mc3p.bin` |

[Project CMake](@${fdBase}$@/Dvp/CMakeLists.txt) consumes FDGEN's device metadata, toolchain and `fd_drv` library. The STM32 platform adds system calls, heap support and ARM exception handlers. FDGEN supplies native MC3P, startup and peripheral interrupt bindings. The [Host MC3P provider](@${fdBase}$@/Dvp/platform/host/Mc3p.cpp) models phase outputs and ADC samples with scheduled sync events and immediate background completion. See [Host MC3P ownership](../fdlib/driver/adr/HostMc3p.md).

For a POSIX stdin/stdout session, build with `python3 tools/fd.py Dvp build --device host --procedure Mc3p --transport Dvp/platform/host/Stdio.cpp`. Send the same ASCII commands as on TCP and read replies from stdout. Closing stdin ends the process. The default TCP transport remains available through the usual build command.

Device selection requires matching platform defaults, FDGEN resources and toolchain files. For example, the STM32F4 linker directory supplies `STM32F401XC_FLASH.ld`. A successful generation alone cannot establish that a different part will link. Review board pin assignments before hardware use.

## Configuration sections

The CLI matches the device prefix to a platform directory. [FdDrvCfg.py](@${fdBase}$@/Dvp/FdDrvCfg.py) loads its defaults, then executes the optional `--config` Python file. Use a trusted file defining one or more of these dictionaries.

| Section | Resolution |
|---|---|
| `commonCfg` | Starts with `Systick`, adds platform modules and applies external entries by module name. Each entry replaces the whole module. STM32 includes `Remap`. A setting affects hardware only if the backend consumes it. |
| `drvCfg` | Defaults to the module named by `--procedure`. An external dictionary replaces the section and must include that module with one instance. Dvp assigns it the name `Dut`. Gpio uses four named pins in one module, `Drive` for output and `Dut`, `Rise` and `Fall` for the three input triggers. |
| `IoPort` | Defaults to Usbxch. An external dictionary replaces the entire section, including any required USB descriptors and pins. Dvp names the single communication instance `Io`. |

A module cannot belong to multiple sections. The resolver combines the sections into the final FDGEN `drvCfg`. The [configuration decision](adr/Configuration.md) explains why nested peripheral settings are never merged.

### Select TIM3 instead of TIM2

Save the following as `Board.py`. The other sections keep their STM32 defaults.

```python
drvCfg = {"Timer": {"instances": [{"name": "Dut", "tim": 3, "irq": {"tim": 4}}]}}
```

```sh
python3 tools/fd.py Dvp build --device stm32f401xc --procedure Timer --config Board.py
```

Check `FdDrv/System.c` for `TIM3_IRQHandler` and `Dut_tim3_irqhandler`. Check the [timer interrupt source](../fdlib/driver/STM32/STM32.md#timer) separately. A vector binding alone does not confirm callback delivery.

### Select a transport

The default [Io.cpp](@${fdBase}$@/Dvp/Io.cpp) uses [Usbxch](../fdlib/driver/Usbxch.md). To replace it, pass `--transport path/to/Io.cpp` and supply the matching `IoPort` through `--config`. Implement `Io_Init`, `Io_Flush`, `Io_Available`, `Io_Write` and `Io_Read` with the [declared signatures](@${fdBase}$@/Dvp/Dvp.h). Keep polling reads nonblocking and return actual byte counts. The shared [blocking helpers](Protocol.md#transport-and-timeouts) handle retries and delimiters.

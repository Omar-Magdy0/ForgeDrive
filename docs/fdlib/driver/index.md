# fdlib drivers

The [driver layer](https://github.com/Omar-Magdy0/ForgeDrive/tree/main/fdlib/driver) exposes operations through shared C declarations and generated instance interfaces. A backend implements those operations for a device or simulation environment. A behavioral driver such as [MC3P](Mc3p.md) coordinates several resources behind a single interface.

See [platform ownership](adr/PlatformOwnership.md), [driver ownership and static binding](adr/Generation.md), [runtime and compile-time dispatch](adr/DriverDispatch.md) and [host MC3P ownership](adr/HostMc3p.md) for the design rationale.

## API navigation

| Operation | Declaration template | Integration contract |
|---|---|---|
| [Initialize and identify the platform](Drv.md) | [Drv.h](@${fdBase}$@/fdlib/driver/Drv.h) — `FdDrv_Init`, `FdDrv_GetUid`, `DRV`, `FDDRV_PLATFORM_*` | Initialize the driver state before using services that depend on it. Inspect generated device macros. |
| Protect a short update | [DrvAtomic.h](@${fdBase}$@/fdlib/driver/DrvAtomic.h) — `FdDrv_AtomicStart`, `FdDrv_AtomicEnd` | Pass each saved state back in reverse nesting order. [Fd::AtomicGuard](@${fdBase}$@/fdlib/fd/Atomic.h) scopes the pair in C++. |
| Delay or measure elapsed cycles | [Drv.h](@${fdBase}$@/fdlib/driver/Drv.h) — `FdDrv_Delay`, `FdDrv_CCntInit`, `FdDrv_CCnt`, `FdDrv_CCntFreq` | Delay takes milliseconds. Check availability and a nonzero frequency before converting a counter difference to time. |
| [Time events, drive PWM and capture edges](Timer.md) | [Timer.h](@${fdBase}$@/fdlib/driver/Timer.h) — `Init`, `Frequency`, `PeriodNs`, `Enable`, `OnPeriod`, `OnChannel` | Configure the time base and channels, then bind callbacks before enabling the counter. Verify the achievable period and callback context. |
| [Read and drive digital pins](Gpio.md) | [Gpio.h](@${fdBase}$@/fdlib/driver/Gpio.h) | Configure each pin once and enable optional input events. |
| [Read digital Hall states](Hall.md) | [Hall.h](@${fdBase}$@/fdlib/driver/Hall.h) | Sample three inputs and receive changed states. |
| [Count quadrature motion](Encoder.md) | [Encoder.h](@${fdBase}$@/fdlib/driver/Encoder.h) | Assign a timer and optionally route an index pulse. |
| Sample an analog input | [Adc.h](@${fdBase}$@/fdlib/driver/Adc.h) — [ADC sampling](Adc.md) | Assign each converter to one driver. |
| [UART](Uart.md) | [Uart.h](@${fdBase}$@/fdlib/driver/Uart.h) — `Init`, `Update`, `Read`, `Write` | Service short bursts with `Update()` and monitor `Errors()`. |
| [Usbxch](Usbxch.md) | [Usbxch.h](@${fdBase}$@/fdlib/driver/Usbxch.h) — `Connected`, `Update`, `Write`, `Read`, `ReadReserve`, `ReadCommit` | Check progress. Retain unsent bytes. Consume both spans before committing for portable behavior. |
| Coordinate phase outputs and measurements | [Mc3p.h](@${fdBase}$@/fdlib/driver/Mc3p.h) | See [MC3P configuration, commands and measurement storage](Mc3p.md). |

## Instances and ownership

The configuration selects instances and binds resources. An instance name becomes part of generated symbols. Renaming it affects callers and callbacks. Keep handle lifetime and initialization consistent with the emitted definitions. Serialize changes to configuration against active callbacks. No shared synchronization or interrupt-safety guarantee applies to every driver.

[Gpio](Gpio.md), [Hall](Hall.md), [Encoder](Encoder.md), [Timer](Timer.md), [MC3P](Mc3p.md) and [Usbxch](Usbxch.md) use [Api.j2](@${fdBase}$@/fdlib/driver/Gen/Api.j2). Choose the binding that fits the caller. All bindings for one instance use the same generated handle. [Drv](Drv.md) exposes plain C functions directly to C and C++.

## Calling a method

For an instance named `Bridge`, these alternatives select the same MC3P operation. The first three are also available from C++.

| Binding | Method | Handle access |
|---|---|---|
| C function with explicit handle | `FdMc3p_Bridge_WriteFloat(&Bridge)` | `&Bridge` |
| C compile-time token | `FdMc3pInst_WriteFloat(Bridge)` | `FdMc3pInst_Handle(Bridge)` |
| C runtime ID | `FdMc3p_WriteFloat(FdMc3pInst_Bridge)` | `FdMc3p_Handle(FdMc3pInst_Bridge)` |
| C++ template specialization | `Fd::Mc3p<FdMc3pInst_Bridge>::WriteFloat()` | `Fd::Mc3p<FdMc3pInst_Bridge>::Handle()` |
| C++ configured alias | `Fd::Bridge::WriteFloat()` | `Fd::Bridge::Handle()` |

- **Token.** Pass the literal configured identifier to an `Inst_` method macro. It forms the instance-specific function name by token pasting and supplies the address of the instance. The matching `Inst_Handle` macro takes the address directly. An enum, pointer or string cannot substitute for the name.
- **Runtime.** The generated `FdMc3pInst` enum assigns zero-based IDs in configuration order. `FdMc3pInst_Count` is an upper bound, never an instance. Validate IDs before dispatch. Unknown IDs yield NULL for handle lookup, no action for void calls and the configured fallback (currently zero or false) for value-returning methods. IDs can change when configuration order changes.
- **C++.** `Fd::Bridge` aliases the specialization. Its static methods require no object. `Instance()` returns the enum ID, `Handle()` returns a reference and `Count()` is inherited from `Fd::Mc3pBase`. C++ callers with runtime IDs can use the C dispatcher.

## Method kinds

The Jinja `EmitApi(prefix, name, instances)` macro generates the enum, helpers, dispatchers, base class, specializations and aliases. Each `EmitMethod` declaration supplies a method name, optional parameters, return type, fallback and kind. Its rendering passes are `cStatic`, `cRuntime`, `cppBase` and `cppInstance`. **Method kind describes the implementation's dependence on an instance.** All generated C++ methods use the C++ static keyword.

| Generator kind | C implementation | Caller semantics |
|---|---|---|
| `instance` (default) | `FdMc3p_Bridge_WriteFloat(&Bridge)` | The instance selects both implementation and handle. |
| `shared` | `FdMc3pHandle_ScaleSet(&Bridge, index, pair)` | One implementation accepts different handles. Token, runtime and C++ calls still select an instance. |
| `static` | `FdMc3pStatic_ScaleCompute(index, gain, offset, pair)` | No handle or ID. Use the C symbol, `Fd::Mc3pBase::ScaleCompute` or the inherited `Fd::Bridge::ScaleCompute`. No token or runtime dispatcher is emitted for this method. |

## Binding events

Methods are called by the consumer. Events are functions the consumer defines for the backend to call. The generated `FdTimerInst_Event(inst, function)` macro forwards to `FDTIMER_BIND_IMPL`, which pastes the prefix, instance token and event name into one C identifier. The macro produces only the symbol name. Supply the return type, parameters and body yourself.

```c
#include "Timer.h"

void FdTimerInst_Event(Pulse, OnPeriod)(void) {
    /* Period work */
}

void FdTimerInst_Event(Pulse, OnChannel)(unsigned int channelNum) {
    (void)channelNum;
}
```

The first definition expands to `void FdTimer_Pulse_OnPeriod(void)`. Defining that symbol directly is equivalent. Include the generated header first so the compiler checks the signature and C++ uses the declared C linkage. Provide exactly one definition per referenced symbol, regardless of how methods are called. There is no runtime registration, implicit handle parameter or automatic forwarding to a C++ object.

The public event macro works only for events the backend actually calls. The separate `__FDGEN__IRQ_BIND(irqName, handler)` directive records a platform interrupt handler during [STM32 generation](STM32/STM32.md). That handler may invoke one or more public events. Consumer callbacks do not need to bind an interrupt vector themselves.

## Driver specialization

1. [Gen.py](@${fdBase}$@/fdlib/driver/Gen/Gen.py) resolves the device and executes a trusted Python configuration. The required `drvCfg` dictionary or function describes drivers and instances. Optional [build settings](#implementation-selection) select which implementations to generate.
2. [Config.py](@${fdBase}$@/fdlib/driver/Gen/Config.py) loads the configuration and validates the public, peripheral and backend fields. [Drv.py](@${fdBase}$@/fdlib/driver/Gen/Drv.py) collects ADC, GPIO and DMA assignments for selected implementations. [Mc3p.py](@${fdBase}$@/fdlib/driver/Gen/Mc3p.py) prepares the shared sector table before considering hardware mappings and the ADC dependency.
3. Platform setup registers additional files, template helpers and optional directive handlers. Jinja renders the selected templates in a temporary directory.
4. [Render.py](@${fdBase}$@/fdlib/driver/Gen/Render.py) processes [FDGEN directives](#post-render-directives), emits device metadata, publishes the files and writes `.fd_manifest`.

Use a **dedicated disposable output directory**. From the repository root, with `cfgFile` and `device` set to a configuration path and target name, run

```sh
out="$(mktemp -d)"
.venv/bin/python fdlib/driver/Gen/Gen.py "$cfgFile" -d "$device" -o "$out"
cat "$out/.fd_manifest"
```

Inspect both `error` and `warning` arrays. Collected errors can coexist with a successful exit code. Missing candidate templates can be skipped. Check the actual files, compile the generated headers and link the selected backend and callbacks before relying on the interface. Change configuration, templates or generator inputs and regenerate. See the [generation decision](adr/Generation.md).

## FdDrvCfg reference

The default input is `FdDrvCfg.py`. A file path or importable module must export `drvCfg`, a dictionary of PascalCase module names to dictionaries, or a function returning that dictionary. Only include the modules you need. `Drv` and `System` are automatic. `Systick` and `Remap` use empty dictionaries. Active Mc3p and Adc implementations select `AdcCommon` automatically. See the [motor control configuration](@${fdBase}$@/ForgeDriveMC/FdDrvCfg.py) and [DVP host defaults](@${fdBase}$@/Dvp/platform/host/FdDrvCfg.py). DVP merges its procedure, I/O and common settings before FDGEN reads them.

Each shared driver module in `fdlib/driver/Gen/` declares its public fields. `Config.py` collects them in a fixed order for validation and the reference tables. Fields apply when their module is selected. Public fields also apply to excluded implementations. Each instance needs a unique C identifier across drivers. Instance order determines dispatch order. The following tables come from the field definitions. Regenerate the tables with `python3 fdlib/driver/Gen/Config.py`.

### Public interfaces

| Field | Type | Range | Default | Purpose |
| --- | --- | --- | --- | --- |
| `AdcCommon.source` | str | — | auto | auto, vrefint, fixed, vrefPlus or channel |
| `AdcCommon.referenceMv` | int | 0–3600 | 0 | Known voltage in mV or zero for automatic |
| `AdcCommon.adc` | int | 0–3 | 0 | Reference converter for channel mode |
| `AdcCommon.channel` | int | -1–15 | -1 | External reference channel |
| `Adc.instances` | list | — | Required | ADC instances |
| `Adc.instances.name` | str | — | Required | API identifier |
| `Adc.instances.adc` | int | 1–3 | Required | Converter number |
| `Adc.instances.channels` | list | — | Required | Ordered external channel numbers |
| `Gpio.instances` | list | — | Required | Digital pins |
| `Gpio.instances.name` | str | — | Required | API identifier |
| `Gpio.instances.initial` | bool | — | False | Initial output or Host input level |
| `Gpio.instances.trigger` | str | — | none | none, rising, falling or both |
| `Hall.instances` | list | — | Required | Digital Hall sensors |
| `Hall.instances.filterNs` | int | 0–1000000 | 0 | Nominal qualification time in ns, zero disables |
| `Hall.instances.name` | str | — | Required | API identifier |
| `Encoder.instances` | list | — | Required | Quadrature encoders |
| `Encoder.instances.name` | str | — | Required | API identifier |
| `Encoder.instances.index` | bool | — | False | Enable index input |
| `Timer.instances` | list | — | Required | Timer instances |
| `Timer.instances.name` | str | — | Required | API identifier |
| `Timer.instances.prescaler` | int | 0–65535 | 0 | Clock divisor minus one |
| `Timer.instances.channels` | list | — | [] | Active channels only |
| `Timer.instances.channels.channel` | int | 1–4 | Required | One-based channel |
| `Timer.instances.channels.mode` | str | — | Required | pwm, compare or capture |
| `Timer.instances.channels.inverted` | bool | — | False | Active low or falling edge |
| `Timer.instances.channels.filter` | int | 0–15 | 0 | Capture filter code |
| `Timer.instances.channels.divider` | int | 1–8 | 1 | Capture edge divisor (1, 2, 4, 8) |
| `Timer.instances.channels.gpio` | dict | — | {} | STM32 PWM or capture pin map |
| `Timer.instances.channels.event` | bool | — | False | Initially deliver channel events |
| `Timer.instances.update` | bool | — | True | Initially deliver update events |
| `Uart.instances` | list | — | Required | UART instances |
| `Uart.instances.name` | str | — | Required | API identifier |
| `Uart.instances.txBufSz` | int | 2–65535 | Required | Transmit buffer in bytes |
| `Uart.instances.rxBufSz` | int | 2–65535 | Required | Receive buffer in bytes |
| `Uart.instances.baud` | int | 1–6000000 | 115200 | Bits per second |
| `Uart.instances.wordLength` | int | 8–9 | 8 | Word bits including parity |
| `Uart.instances.parity` | str | — | none | none, even or odd |
| `Uart.instances.stopBits` | int | 1–2 | 1 | Stop bits |
| `Usbxch.instances` | list | — | Required | Exchange instances |
| `Usbxch.instances.name` | str | — | Required | API identifier |
| `Usbxch.instances.txBufSz` | int | 1–∞ | Required | Transmit buffer in bytes |
| `Usbxch.instances.rxBufSz` | int | 1–∞ | Required | Receive buffer in bytes |
| `Mc3p.instances` | list | — | Required | Bridge instances |
| `Mc3p.instances.name` | str | — | Required | API identifier |
| `Mc3p.vsScl` | int | 1–∞ | Required | Voltage scale in V |
| `Mc3p.csScl` | int | 1–∞ | Required | Current scale in A |
| `Mc3p.adcRes` | int | 1–31 | Required | ADC resolution in bits |

### Mc3p implementation

| Field | Type | Range | Default | Purpose |
| --- | --- | --- | --- | --- |
| `Mc3p.currentSensing` | dict | — | Required | Sensing settings |
| `Mc3p.currentSensing.topology` | str | — | Required | Current sensor layout |
| `Mc3p.instances.pwm` | dict | — | Required | Phase output map |
| `Mc3p.instances.gpio` | dict | — | Required | Signal pin map |
| `Mc3p.instances.analog` | dict | — | Required | ADC settings |
| `Mc3p.instances.analog.inj` | dict | — | Required | Injected signal map |

### Host implementations

| Field | Type | Range | Default | Purpose |
| --- | --- | --- | --- | --- |
| `Gpio.instances.mode` | str | — | Required | IN, OUT_PP or OUT_OD |
| `Uart.instances.index` | int | 0–15 | Required | Virtual UART index |
| `AdcCommon.simulatedMv` | int | 0–3600 | 3300 | Simulated full scale in mV |
| `AdcCommon.inputMv` | int | -1–3600 | -1 | Simulated channel voltage in mV or minus one for known voltage |

### STM32 implementations

| Field | Type | Range | Default | Purpose |
| --- | --- | --- | --- | --- |
| `Uart.instances.uart` | int | 1–6 | Required | Peripheral number |
| `Uart.instances.irq` | dict | — | Required | Priority map with uart |
| `Uart.instances.gpio` | dict | — | Required | TX and RX pin map |
| `Uart.instances.dma` | dict | — | Required | TX and RX stream and priority map |
| `Gpio.instances.gpio` | dict | — | Required | Single pin map with pin |
| `Gpio.instances.irq` | dict | — | {} | Priority map with gpio for interrupt inputs |
| `Hall.instances.tim` | int | 2–5 | Required | Hall timer |
| `Hall.instances.gpio` | dict | — | Required | Channels 1, 2 and 3 in abc order |
| `Hall.instances.irq` | dict | — | Required | Priority map with hall |
| `Encoder.instances.tim` | int | 1–5 | Required | Encoder timer |
| `Encoder.instances.gpio` | dict | — | Required | Timer inputs a and b and optional index z |
| `Encoder.instances.irq` | dict | — | {} | Priority map with index when configured |
| `Encoder.instances.filter` | int | 0–15 | 0 | Timer input filter code |
| `Encoder.instances.inverted` | bool | — | False | Invert phase A |
| `Timer.instances.tim` | int | 1–∞ | Required | Timer number |
| `Timer.instances.irq` | dict | — | Required | Priority map with tim |
| `Usb.vid` | int | 0–65535 | Required | Vendor ID |
| `Usb.pid` | int | 0–65535 | Required | Product ID |
| `Usb.langIdString` | int | 0–65535 | Required | Language ID |
| `Usb.manufacturerString` | str | — | Required | Manufacturer descriptor |
| `Usb.product` | str | — | Required | Product descriptor |
| `Usb.configuration` | str | — | Required | Configuration descriptor |
| `Usb.interface` | str | — | Required | Interface descriptor |
| `Usb.gpio` | dict | — | Required | DP and DM signal pin map |
| `Usb.irq` | dict | — | Required | Priority map with usb |
| `Mc3p.currentSensing.calSplLog2` | int | 0–20 | 10 | Base-2 log of calibration sample count |
| `Mc3p.instances.irq` | dict | — | Required | Priority map with bg, tim and sync |

### Validation and compatibility

FDGEN rejects malformed module dictionaries, invalid instance identifiers, duplicate names, invalid hook definitions and values outside the table constraints before rendering. Previously some of these inputs reached Jinja or the compiler. A pre-existing `temp` directory inside the destination also stops generation. Remove stale staging files before retrying. Unknown extension fields remain available to templates. A missing field in the tables fails validation unless it has a default. Resource conflicts and invalid directive priorities still use manifest diagnostics.

### Resource assignments and dependencies

- `gpio` maps signal names to (port letter, pin number, mode, pull, speed). STM32 uses pins 0–15, modes `AN`, `IN`, `OUT` or `AF` plus alternate number, optionally with a suffix such as `AF10_PP`. Pull is `None`, `PU` or `PD`. Speed is `low`, `medium`, `high`, `veryHigh` or `None` for low. Use `OUT_PP` for push-pull and `OUT_OD` for open-drain outputs. GPIO and DMA claims are exclusive by pin and configured DMA identifier. Conflicts appear in the manifest.
- `irq` maps signal names to integer NVIC priorities. Shared vectors use the lowest number. `Mc3p.instances[].irq.bkin` is optional and unused. `Timer.instances[].tim` selects the timer peripheral. Host timers use simulated scheduling and need only a name.
- STM32 `Usb` owns the descriptor and pin setup. Use `dp` and `dm` for the data pins. `Usb.class` is optional application metadata. The STM32 exchange implementation uses the XCH class and requires USB support. Host exchange uses TCP. Both sizes must be positive integers. Active host RX requires 2–65535 bytes and host TX has no ring capacity limit. Active STM32 TX requires 2–65535 bytes and RX requires `XCH_OUT_MPS + 1` through 65535 bytes (currently 65–65535). Each ring reserves one slot. FDGEN reads the packet size from the XCH header and the generated C checks it again.
- MC3P scales and resolution feed the public fixed-point conversions. `currentSensing.topology` selects the current reconstruction. STM32 accepts `twoInline`, `twoShunt` or `threeShunt`. Shared preparation also recognizes `inline` and `singleShunt` without deriving a trap current vector for them.
- STM32 requires `adcRes = 12`, `analog.adc = 1` and `pwm.tim = 1`. Each of `uh`, `ul`, `vh`, `vl`, `wh`, `wl` maps to (active level, signed channel). High sides must use each integer channel 1, 2 and 3 exactly once. Each low side must use the negative of its own high-side channel. For example, `uh = (1, 3)` requires `ul = (1, -3)`. Match PWM signals to GPIO entries. Host simulation can use empty PWM and GPIO maps.
- `analog.inj` and STM32 `analog.bg` map names to (ADC channel, sampling cycles). STM32F4 accepts integer ADC1 channels 0–18 and sampling times of 3, 15, 28, 56, 84, 112, 144 or 480 cycles. These limits describe LL selectors. Check the selected device and board for channel availability. Both tuple values are required. FDGEN preserves insertion order for background ranks and for the current channels in calibration and SVM. Calibration starts at rank 1. SVM reserves rank 1 for bus voltage, then uses the same current order from rank 2. STM32 injected inputs require `vsbus`, `vsu`, `vsv`, `vsw` and two or three of `csu`, `csv`, `csw` according to topology. Host sector preparation uses the phase voltages and configured currents. STM32 requires 1–8 background entries and `dma.bg` as (resource, priority), with `DMA2_STREAM0_CH0` or `DMA2_STREAM4_CH0` and priority `low`, `medium`, `high` or `veryHigh`. See [MC3P acquisition](STM32/Mc3p.md).
- Optional `hooks` maps `preSetup`, `postSetup`, `postRender` and `postDirectives` to callables receiving the generation context or `None`. Configuration callbacks run before backend callbacks at the same stage. Each run copies the driver dictionaries before adding defaults and derived fields.
- FDGEN calls `drvCfg(ctx)` once after device discovery. Use `ctx["device"]` to select drivers. FDGEN checks and deep-copies the returned dictionary before resolving drivers and allocating resources. To pass configuration choices to a consumer, add JSON-compatible values to `ctx["configExports"]`. FDGEN includes this dictionary in `.fd_manifest` when nonempty.

### FDGEN architecture

Start with the driver name in the selected platform's `Gen/` directory. The host and STM32 `Gen.py` files import driver modules explicitly, combine their `FIELDS` in validation order and call setup functions in dependency order. The shared pipeline calls driver validators during configuration and resource collection. STM32 setup then checks the selected device and coordinates shared timers and EXTI lines. Host setup selects simulation headers.

STM32 [Dev.py](@${fdBase}$@/fdlib/driver/stm32/Gen/Dev.py) reads CMSIS definitions through `CParse.py` and owns the timer and UART routes. [Gen.py](@${fdBase}$@/fdlib/driver/stm32/Gen/Gen.py) registers `ParseDma` to translate DMA identifiers for UART and MC3P templates. Driver modules decide which settings to generate. The matching C templates write the registers using vendor definitions. `Gpio.py` emits pin initialization before directive processing so [System.py](@${fdBase}$@/fdlib/driver/stm32/Gen/System.py) can include GPIO clocks in the final clock and interrupt setup.

**UART reference pattern.** Follow `Uart.instances` from the [shared UART fields](@${fdBase}$@/fdlib/driver/Gen/Uart.py) to [host Uart.py](@${fdBase}$@/fdlib/driver/host/Gen/Uart.py) or [STM32 Uart.py](@${fdBase}$@/fdlib/driver/stm32/Gen/Uart.py). Both `ValidateUart` functions return the resource identity for duplicate checks. Host maps the index to a TCP port. STM32 selects the peripheral and checks pin and DMA routes. After CMSIS discovery, `Uart.Setup` verifies the peripheral and IRQ before [Uart.c](@${fdBase}$@/fdlib/driver/stm32/Uart.c) renders the transfers.

### Extending FDGEN

- Add a platform module named for the driver when it needs Python logic. Import it in the platform `Gen.py` and merge its `FIELDS` if it defines platform inputs. Call validation before resource collection when it derives claims. Call `Setup(ctx)` from the platform when preparation needs device discovery or extra files. Respect `ctx["exclude"]` and update the host generation dependencies in `fdlib/CMakeLists.txt` for new host modules.

- Add a peripheral using its shared header and platform templates. For derived data, register a module in `Drv.py` under `PERIPHERALS`. Its `FIELDS` describe implementation inputs and `Prepare(ctx, backend)` prepares template values. Keep public data available when excluded. Use the platform generator for device-specific constraints.
- Add an option to the owning `FIELDS` dictionary. Use a dotted path through dictionaries and instance lists. Specify type, purpose, bounds and any integer default in `Field`. Add cross-field checks to the peripheral or backend and consume the normalized value in the template. Update the tables and exercise omitted, valid and invalid values. Keep hardware limits in the backend. For STM32 MC3P, `PreparePwm` maps phases to timer channels and `PrepareAcquisition` assigns ranks and scale identities. Templates render those decisions as direct operations. Add family-specific ADC capabilities alongside the corresponding LL support.
- Extend a family in the backend `Gen/Dev.py` and verify CMSIS headers, resource mappings, family templates and build files. Family metadata alone does not establish build support. For a new platform add its prefix to `Gen.py`, implement `LoadDevMeta(ctx)` and `Setup(ctx)`, then provide platform templates. Register optional helpers and directives through the existing setup path.
- Run `python3 -m unittest discover -s tools -p test_fdgen.py` and `python3 tools/fd.py test debug`. Compare complete output trees at the same destination and on the same host because manifests include paths and host metadata. Build the target with the project CLI.

### Implementation selection

Top-level `drvCfg` keys must match the module spelling, including case. Use camelCase fields such as `Usbxch.instances[].txBufSz` and `Mc3p.adcRes`. To provide a replacement for every instance of a configured driver, add a separate dictionary in the same Python file.

```python
buildCfg = {"exclude": ["Mc3p", "Timer"]}
```

Omitting `buildCfg`, using `{}` or supplying an empty list keeps the default selection. Each exclusion must name a configured, default or required driver. Use `Timer`, for example, rather than an instance name or a filename. Unknown names fail generation.

FDGEN keeps public headers and shared inline behavior. In this example, `Mc3p.h` still contains sector data, and `Timer.h` still provides `PeriodNs`. The excluded implementations supply no platform sources, resource claims or directives. Only supply the fields needed by the public interfaces. A separately configured `Adc` remains selected when `Mc3p` is excluded. Likewise, `Usb` owns STM32 USB resources independently of `Usbxch`.

Link the replacement sources from the consumer build, outside the disposable output tree. Provide the referenced functions and instance handles with the generated linkage. FDGEN supplies no fallback. Check dependencies of retained drivers, including any required backend headers. Replacing STM32 `System` also transfers responsibility for startup, GPIO, clock and interrupt emission to the consumer.

### Post-render directives

A platform can set `ctx["directives"]` in `Setup` to a dictionary mapping names to functions. Each handler receives `(ctx, location, *args)`. Platforms without a dictionary skip discovery.

After Jinja finishes, FDGEN runs the optional `postRender` callbacks, scans rendered files in sorted path order and each file in source order, then runs the optional `postDirectives` callbacks. A directive occupies its own line, for example `__FDGEN__IRQ_BIND(TIM2, PulseHandler);`. The semicolon is optional. Arguments are comma-separated strings with surrounding whitespace removed. Nested expressions and quoted commas are unsupported. Unknown directives produce a diagnostic with the staged file path and one-based line number.

On [STM32](STM32/STM32.md#how-the-backend-specializes-drivers), GPIO initialization contributes clock requests before the scan. The platform handlers resolve resources and accumulate bindings before system emission. See the [integration checks](@${fdBase}$@/tools/test_fdgen.py) for shared interrupt order, exclusion and a linked replacement.

### Writing FDGEN templates

[Gen.py](@${fdBase}$@/fdlib/driver/Gen/Gen.py) configures one Jinja environment for driver sources, [API macros](@${fdBase}$@/fdlib/driver/Gen/Api.j2) and generated build files. In C and C++, the delimiters use comment syntax so editors can parse the surrounding declarations.

| Purpose | Syntax |
|---|---|
| Substitute a value | `/*@ expression @*/` |
| Run a statement on its own line | `//@% statement` |
| Run an inline statement | `/*@% statement %@*/` |
| Omit a line comment from output | `//@# comment` |
| Omit a block comment from output | `/*@# comment #@*/` |

Prefer line statements for loops, conditions, imports and assignments. Use inline blocks when a line break would split a C macro. Keep the full generated prefix, including its final underscore, inside the expression.

```cpp
//@% for inst in Timer.instances
//@% set prefix = "FdTimer_" ~ inst.name ~ "_"
void /*@ prefix -@*/ OnPeriod(void);
void /*@ prefix -@*/ OnChannel(unsigned int channelNum);
//@% endfor
```

For an instance named `Pulse`, clangd sees `OnPeriod` and Jinja emits `FdTimer_Pulse_OnPeriod`. The minus in `-@*/` consumes all following whitespace, including newlines inserted by clang-format. Use plain `@*/` where a space or line break separates tokens. For a fully computed name, put the entire token inside one expression.

The [driver formatter settings](@${fdBase}$@/fdlib/driver/.clang-format) protect directive comments and retain include order. Neither clangd nor clang-format evaluates Jinja. Generated includes, missing operands and mutually exclusive branches can still confuse them. After formatting, regenerate, inspect the expanded symbols and interrupt bindings, and compile the generated sources.

## Platforms

| Backend | Scope |
|---|---|
| [Host](Host/Host.md) | Simulation services, timing, locking and provider boundaries |
| [STM32](STM32/STM32.md) | CMSIS feature discovery, FDGEN, IRQ binding and [MC3P implementation](STM32/Mc3p.md) |

Return to [fdlib](../index.md).

# fdlib drivers

The [driver layer](https://github.com/Omar-Magdy0/ForgeDrive/tree/main/fdlib/driver) exposes operations through shared C declarations and generated instance interfaces. A backend implements those operations for a device or simulation environment. A behavioral driver such as [MC3P](Mc3p.md) coordinates several resources behind a single interface.

See [platform ownership](adr/PlatformOwnership.md), [driver ownership and static binding](adr/Generation.md), [runtime and compile-time dispatch](adr/DriverDispatch.md) and [host MC3P ownership](adr/HostMc3p.md) for the design rationale.

## API navigation

| Operation | Declaration template | Integration contract |
|---|---|---|
| [Initialize and identify the platform](Drv.md) | [Drv.h](@${fdBase}$@/fdlib/driver/Drv.h) — `FdDrv_Init`, `FdDrv_GetUid`, `DRV`, `FDDRV_PLATFORM_*` | Initialize the driver state before using services that depend on it. Inspect generated device macros. |
| Protect a short update | [DrvAtomic.h](@${fdBase}$@/fdlib/driver/DrvAtomic.h) — `FdDrv_AtomicStart`, `FdDrv_AtomicEnd` | Pass each saved state back in reverse nesting order. [Fd::AtomicGuard](@${fdBase}$@/fdlib/fd/Atomic.h) scopes the pair in C++. |
| Delay or measure elapsed cycles | [Drv.h](@${fdBase}$@/fdlib/driver/Drv.h) — `FdDrv_Delay`, `FdDrv_CCntInit`, `FdDrv_CCnt`, `FdDrv_CCntFreq` | Delay takes milliseconds. Check availability and a nonzero frequency before converting a counter difference to time. |
| [Schedule periodic work](Timer.md) | [Timer.h](@${fdBase}$@/fdlib/driver/Timer.h) — `Init`, `Frequency`, `PeriodNs`, `Enable`, `OnPeriod`, `OnChannel` | Configure the instance and supply required callbacks before enabling it. Verify the achievable period and callback context. |
| Sample an analog input | [Adc.h](@${fdBase}$@/fdlib/driver/Adc.h) — `FdAdc_Calibrate`, `FdAdc_SampleSingle` | Check backend availability and ownership of the converter before sharing it with a scan. |
| [Usbxch](Usbxch.md) | [Usbxch.h](@${fdBase}$@/fdlib/driver/Usbxch.h) — `Connected`, `Update`, `Write`, `Read`, `ReadReserve`, `ReadCommit` | Check progress. Retain unsent bytes. Consume both spans before committing for portable behavior. |
| Coordinate phase outputs and measurements | [Mc3p.h](@${fdBase}$@/fdlib/driver/Mc3p.h) | See [MC3P configuration, commands and measurement storage](Mc3p.md). |

## Instances and ownership

The configuration selects instances and binds resources. An instance name becomes part of generated symbols. Renaming it affects callers and callbacks. Keep handle lifetime and initialization consistent with the emitted definitions. Serialize changes to configuration against active callbacks. No shared synchronization or interrupt-safety guarantee applies to every driver.

[Timer](Timer.md), [MC3P](Mc3p.md) and [Usbxch](Usbxch.md) use [Api.j2](@${fdBase}$@/fdlib/driver/Gen/Api.j2). Choose the binding that fits the caller. All bindings for one instance use the same generated handle. [Drv](Drv.md) exposes plain C functions directly to C and C++.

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

1. [Gen.py](@${fdBase}$@/fdlib/driver/Gen/Gen.py) resolves the device and executes a trusted Python configuration. The required `drvCfg` dictionary describes drivers and instances. Optional [build settings](#implementation-selection) select which implementations to generate.
2. [Drv.py](@${fdBase}$@/fdlib/driver/Gen/Drv.py) collects GPIO and DMA assignments for selected implementations. [Mc3p.py](@${fdBase}$@/fdlib/driver/Gen/Mc3p.py) prepares the shared sector table before considering hardware mappings and the ADC dependency.
3. Platform setup registers additional files, template helpers and optional directive handlers. Jinja renders the selected templates in a temporary directory.
4. The common generator processes [FDGEN directives](#post-render-directives), emits device metadata, publishes the files and writes `.fd_manifest`.

Use a **dedicated disposable output directory**. From the repository root, with `cfgFile` and `device` set to a configuration path and target name, run

```sh
out="$(mktemp -d)"
.venv/bin/python fdlib/driver/Gen/Gen.py "$cfgFile" -d "$device" -o "$out"
cat "$out/.fd_manifest"
```

Inspect both `error` and `warning` arrays. Collected errors can coexist with a successful exit code. Missing candidate templates can be skipped. Check the actual files, compile the generated headers and link the selected backend and callbacks before relying on the interface. Change configuration, templates or generator inputs and regenerate. See the [generation decision](adr/Generation.md).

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

After Jinja finishes, FDGEN runs the optional `beforeDirectives` callback, scans rendered files in sorted path order and each file in source order, then runs the optional `afterDirectives` callback. A directive occupies its own line, for example `__FDGEN__IRQ_BIND(TIM2, PulseHandler);`. The semicolon is optional. Arguments are comma-separated strings with surrounding whitespace removed. Nested expressions and quoted commas are unsupported. Unknown directives produce a diagnostic with the staged file path and one-based line number.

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

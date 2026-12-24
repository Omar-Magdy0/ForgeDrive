# fdlib drivers

The [driver layer](https://github.com/Omar-Magdy0/ForgeDrive/tree/main/fdlib/driver) exposes operations through shared C declarations and generated instance interfaces. A backend implements those operations for a device or simulation environment. A behavioral driver such as [MC3P](Mc3p.md) coordinates several resources behind a single interface.

See [platform ownership](adr/PlatformOwnership.md), [driver ownership and static binding](adr/Generation.md), [runtime and compile-time dispatch](adr/DriverDispatch.md) and [host MC3P ownership](adr/HostMc3p.md) for the design rationale.

## API navigation

| Operation | Declaration template | Integration contract |
|---|---|---|
| [Initialize and identify the platform](Drv.md) | [Drv.h](@${fdBase}$@/fdlib/driver/Drv.h) — `FdDrv_Init`, `DRV`, `FDDRV_PLATFORM_*` | Initialize the driver state before using services that depend on it. Inspect generated device macros. |
| Protect a short update | [DrvAtomic.h](@${fdBase}$@/fdlib/driver/DrvAtomic.h) — `FdDrv_AtomicStart`, `FdDrv_AtomicEnd` | Pass each saved state back in reverse nesting order. [Fd::AtomicGuard](@${fdBase}$@/fdlib/fd/Atomic.h) scopes the pair in C++. |
| Delay or measure elapsed cycles | [Drv.h](@${fdBase}$@/fdlib/driver/Drv.h) — `FdDrv_Delay`, `FdDrv_CCntInit`, `FdDrv_CCnt`, `FdDrv_CCntFreq` | Delay takes milliseconds. Check availability and a nonzero frequency before converting a counter difference to time. |
| [Schedule periodic work](Timer.md) | [Timer.h](@${fdBase}$@/fdlib/driver/Timer.h) — `Init`, `Frequency`, `PeriodNs`, `Enable`, `OnPeriod`, `OnChannel` | Configure the instance and supply required callbacks before enabling it. Verify the achievable period and callback context. |
| Sample an analog input | [Adc.h](@${fdBase}$@/fdlib/driver/Adc.h) — `FdAdc_Calibrate`, `FdAdc_SampleSingle` | Check backend availability and ownership of the converter before sharing it with a scan. |
| [Usbxch](Usbxch.md) | [Usbxch.h](@${fdBase}$@/fdlib/driver/Usbxch.h) — `Connected`, `Update`, `Write`, `Read`, `ReadReserve`, `ReadCommit` | Check progress. Retain unsent bytes. Consume both spans before committing for portable behavior. |
| Coordinate phase outputs and measurements | [Mc3p.h](@${fdBase}$@/fdlib/driver/Mc3p.h) | See [MC3P configuration, commands and measurement storage](Mc3p.md). |

## Instances and ownership

The configuration selects instances and binds resources. An instance name becomes part of generated symbols. Renaming it affects callers and callbacks. Keep handle lifetime and initialization consistent with the emitted definitions. Serialize changes to configuration against active callbacks. No shared synchronization or interrupt-safety guarantee applies to every driver.

[Timer](Timer.md), [MC3P](Mc3p.md) and [Usbxch](Usbxch.md) use [api.j2](@${fdBase}$@/fdlib/driver/gen/api.j2). Choose the binding that fits the caller. All bindings for one instance use the same generated handle. [Drv](Drv.md) exposes plain C functions directly to C and C++.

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

The Jinja `api(prefix, name, instances)` macro generates the enum, helpers, dispatchers, base class, specializations and aliases. Each `api_method` declaration supplies a method name, optional parameters, return type, fallback and kind. Its rendering passes are `c_static`, `c_runtime`, `cpp_base` and `cpp_instance`. **Method kind describes the implementation's dependence on an instance.** All generated C++ methods use the C++ static keyword.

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

The public event macro works only for events the backend actually calls. The separate `__FDGEN__IRQ_BIND(irq_name, handler)` directive records a platform interrupt handler during [STM32 generation](STM32/STM32.md). That handler may invoke one or more public events. Consumer callbacks do not need to bind an interrupt vector themselves.

## Driver specialization

1. [generate.py](@${fdBase}$@/fdlib/driver/gen/generate.py) resolves the device through platform metadata, executes the supplied Python configuration and reads its `config` dictionary. Use trusted inputs. Top-level keys select candidate driver filenames.
2. [drv.py](@${fdBase}$@/fdlib/driver/gen/drv.py) collects GPIO and DMA assignments and derives MC3P mappings when the configuration includes a hardware-backed `mc3p` instance. See [external bridges](Mc3p.md#external-bridge).
3. Platform setup adds files, device capabilities and template helpers. Jinja renders the selected templates into a temporary directory. Some C and C++ files are templates and cannot be compiled directly.
4. The platform FDGEN hook processes rendered output. Its work varies by [backend](#platforms). The generator replaces the destination contents and writes `.fd_manifest` with device metadata, generated paths and diagnostics.

Use a **dedicated disposable output directory**. From the repository root, with `configFile` and `device` set to a configuration path and target name, run

```sh
out="$(mktemp -d)"
venv/bin/python fdlib/driver/gen/generate.py "$configFile" -d "$device" -o "$out"
cat "$out/.fd_manifest"
```

Inspect both `error` and `warning` arrays. Collected errors can coexist with a successful exit code. Missing candidate templates can be skipped. Check the actual files, compile the generated headers and link the selected backend and callbacks before relying on the interface. Change configuration, templates or generator inputs and regenerate. See the [generation decision](adr/Generation.md).

## Platforms

| Backend | Scope |
|---|---|
| [Host](Host/Host.md) | Simulation services, timing, locking and provider boundaries |
| [STM32](STM32/STM32.md) | CMSIS feature discovery, FDGEN, IRQ binding and [MC3P implementation](STM32/Mc3p.md) |

Return to [fdlib](../index.md).

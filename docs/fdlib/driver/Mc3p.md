# MC3P three-phase bridge driver

MC3P combines phase-state and duty commands with measurements synchronized to modulation. A separate background scan serves slower channels. The caller chooses the control algorithm, supplies calibrated scales and owns the callback workload.

Start with the [driver model](index.md) and [declaration template](@${fdBase}$@/fdlib/driver/Mc3p.h). The following names use a generated instance called `Bridge`. Substitute the configured name consistently. Check [host provider requirements](Host/Host.md) or [STM32 resource and implementation limits](STM32/Mc3p.md) before relying on a feature.

## Types and macros

| [Mc3p.h](@${fdBase}$@/fdlib/driver/Mc3p.h) types | Purpose |
|---|---|
| `FdMc3pInst`, `FdMc3pHandle`, `FdMc3pConfig` | Runtime ID, mutable instance state and configuration. `FdMc3pInst_Count` is the number of instances. |
| `FdMc3pMode`, `FdMc3pSector`, `FdMc3pPhaseState`, `FdMc3pSectorMap` | Operating mode, sector and U/V/W states. `IS_TRAP_SECTOR` and `IS_SVM_SECTOR` classify sectors. |
| `FdMc3pCsType`, `FdMc3pSync`, `FdMc3pSvmData`, `FdMc3pTrapData` | Sensing topology, logical scale index and scan destinations. `FDMC3P_SYNC_CHANNELS_MAX` and `FDMC3P_BG_CHANNELS_MAX` bound storage. |

See [conversion macros](#units-and-scaling) and [handle access for every binding](index.md#calling-a-method).

## Methods

Use any [binding](index.md#calling-a-method). Init, ReconfigurePwm, BgStartConv, ReadSync and all Write methods are instance-specific. ScaleSet and ScaleGet are shared handle methods. For example, `FdMc3pInst_ScaleSet(Bridge, index, pair)` and `FdMc3p_ScaleSet(FdMc3pInst_Bridge, index, pair)` both forward to `FdMc3pHandle_ScaleSet(&Bridge, index, pair)`. ScaleCompute is [instance-independent](index.md#method-kinds). The plain inline helpers `FdMc3p_Sector2Mode` and `FdMc3p_SaturateQ15` take their inputs directly.


| Operation | Generated API from [Mc3p.h](@${fdBase}$@/fdlib/driver/Mc3p.h) | Contract |
|---|---|---|
| Select an instance | `Fd::Mc3pBase::Count()`, `Fd::Bridge::Instance()`, `Fd::Bridge::Handle()` | Returns the count, instance ID or a reference to the shared `FdMc3pHandle`. No handle copy is needed. |
| Initialize | `Fd::Bridge::Init()`, `ReconfigurePwm()` | Populate [configuration](#configuration-and-lifetime) first. These operations return void. |
| Scale a channel | `ScaleCompute`, `ScaleSet`, `ScaleGet` | Use a valid `FdMc3pSync` index and [coefficient storage](#units-and-scaling). |
| Control phases | `WritePhaseState`, `WritePhaseDuty`, `WriteFloat` | Direct U, V, W commands or a coordinated request to float all phases. |
| Trigger emergency fault | `SwFault` | Generate the platform fault mechanism, float all phases and latch the power-stage shutdown until explicit recovery. |
| Modulate | `WriteTrap`, `WriteSvm`, `FdMc3p_Sector2Mode` | [Sector and duty behavior](#modulation). A direct phase write does not perform a full mode transition. |
| Read a synchronized scan | `Fd::Bridge::ReadSync` | Supply a [mode-specific destination](#measurements). |
| Request a background scan | `Fd::Bridge::BgStartConv()` | Completion depends on the backend. Observe the handle's `bgData` lifetime. |

## Events

Use the [event binding macro](index.md#binding-events) or the corresponding C symbol from [Mc3p.h](@${fdBase}$@/fdlib/driver/Mc3p.h). Both callbacks take no arguments.

| Definition signature | Expanded symbol | When called |
|---|---|---|
| `void FdMc3pInst_Event(Bridge, OnSyncScan)(void)` | `FdMc3p_Bridge_OnSyncScan` | Synchronized scan completion. Read the matching result before changing modes. |
| `void FdMc3pInst_Event(Bridge, OnBgScan)(void)` | `FdMc3p_Bridge_OnBgScan` | Background scan completion where supported. Observe buffer reuse. |

## Configuration and lifetime

| Input | Meaning |
|---|---|
| `Mc3p.vsScl`, `Mc3p.csScl` | Shared full-scale voltage and current. Use positive, nonzero values. |
| `Mc3p.currentSensing.topology` | Selects phase mappings. Configuration names are `twoInline`, `twoShunt`, `threeShunt`, `singleShunt` and `inline`. Check [STM32 limitations](STM32/Mc3p.md) before selecting a topology. |
| `Mc3p.instances` | Each entry names an instance and supplies resource assignments. [Mc3p.py](../../../fdlib/driver/Gen/Mc3p.py) derives sector tables and sensing maps before rendering. |
| `FdMc3pConfig` in the handle | Runtime `pwm_hz`, `deadtime_ns`, fractional `minDuty` and `maxDuty`, current threshold `dtcThresh`, compensation flag `dtcActive` and startup flag `offsetCalib`. |

1. Initialize the platform and arrange callback definitions. Set the handle configuration and channel coefficients before consuming scans. Use a positive achievable PWM rate and ordered duty fractions within [0, 1]. Validate limits before calling the void interface.
2. Call Init from a context that permits backend initialization and optional blocking calibration. The shared path converts duty bounds using 32767, converts the threshold to current Q15 and initializes the sector to Float and mode to None.
3. Coordinate command writes and reads with callback execution. The handle contains mutable mode, sector, duty and measurement state. A shared reference provides no locking.
4. Serialize PWM changes against active use. Update the configuration and call ReconfigurePwm. Verify which cached fields the backend refreshes. This operation does not imply a full initialization or calibration.

## Modulation

- **Direct control.** `FdMc3pPhaseState` selects Float, HPwm, LPwm, Comp, HOn or LOn per phase. WritePhaseDuty takes three signed Q15 commands. WriteFloat requests Float on all phases, writes zero duties and returns the logical mode to None.
- **Software fault.** `SwFault` generates the platform emergency shutdown and keeps normal phase and duty operations separate from output gating. On STM32 it generates TIM1/TIM8 break event BG and relies on MOE inhibition; PWM and phase registers may continue updating while MOE remains cleared. The handle enters Float, mode None and zero duties. Physical outputs require explicit initialization/recovery to set MOE again. `WriteFloat` only requests the normal float control state and does not generate or clear an emergency fault.
- **Trapezoidal.** WriteTrap accepts `FdMc3pSector_Trap1` through `Trap6`. Other sectors return without updating the command. The generated table assigns complementary drive, low-side on and floating phases. The compensated duty is shared across phases. Use nonnegative Q15 duty. Generated wrappers take `int16_t` while the underlying instance function takes `uint16_t`.
- **Space vector.** WriteSvm accepts normalized Q15 α and β. It computes U = α, V = −α/2 + √3 β/2 and W = −α/2 − √3 β/2 using quantized coefficients. Phase signs select the sector before compensation. The common offset centers the extrema about the configured duty midpoint. The shared code saturates to signed 16-bit range. Backend duty limits still matter.
- **Zero vector.** With α = β = 0, the sign code selects the Float sector but the duty calculation still runs. Use WriteFloat for an explicit phase-state change.

The shared compensation magnitude is zero when disabled. When enabled it uses deadtime in seconds times PWM frequency times 32767, rounded for positive inputs. Polarity changes above the positive or below the negative current threshold and persists inside the band. The backend must supply current updates.

## Measurements

Positive phase current flows from the bridge output into the winding. Account for sensor polarity in scaling. Two measured phases allow reconstruction of the third under the zero-sum assumption. A DC-link shunt additionally needs switching-state and return-path sign information. A `FdMc3pCsType` enum value alone does not establish an implemented reconstruction path.

| Active scan | Caller-owned destination | Valid quantities |
|---|---|---|
| SVM | `FdMc3pSvmData` | Bus voltage and U, V, W currents |
| Trap | `FdMc3pTrapData` | Bus voltage, back EMF and bus current |

ReadSync takes `void*` without a size or tag. Pass a writable, aligned object for the scan that completed. Read before changing sector or mode. Do not use the smaller trap object for an SVM result. None and Calib have no complete measurement contract. Background samples use separate handle storage, up to `FDMC3P_BG_CHANNELS_MAX` (8) unsigned 16-bit entries. Copy any required stable snapshot before reuse.

Example for a callback that has established an SVM scan and kept its mode stable during the read.

```cpp
#include "Mc3p.h"

float ReadPhaseU() {
    FdMc3pSvmData scan{};
    Fd::Bridge::ReadSync(&scan);
    return FDMC3P_CS2F(scan.cU_Q15);
}
```

## Units and scaling

The current interface uses **Q15**. The earlier guide's Q31 names and independent MC3P tick configuration do not describe this template. PWM frequency belongs to the runtime configuration.

- `FDMC3P_VS2F` and `FDMC3P_CS2F` multiply the signed raw value by its physical scale and divide by 32768. A raw current of 16384 at a 50 A scale represents 25 A.
- `FDMC3P_F2VS` and `FDMC3P_F2CS` perform the inverse scaling and cast to `int16_t` without saturation. Keep the scaled value representable. Positive full scale would produce 32768.
- ScaleCompute writes a pair of `int16_t` coefficients. ScaleSet copies both into `syncScale`. ScaleGet decodes the stored gain and offset through writable pointers. `FdMc3pSync_CsBus` aliases `FdMc3pSync_CsU` among seven logical slots. Check when active scan coefficients are refreshed.

## Verification

Generate the selected instance and compile callers against its header. Link all referenced callbacks. Check phase order across six trap sectors, invalid-sector rejection, zero vector, duty extremes and compensation threshold crossings. Verify sensor sign, offset and reconstructed current with independent reference inputs. Confirm callback cadence, phase timing and buffer ownership on the actual backend. Header compilation alone establishes none of these runtime properties.

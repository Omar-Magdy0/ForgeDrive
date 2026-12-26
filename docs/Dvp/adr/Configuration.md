# Bind Dut and Io independently of board resources

**Status** Accepted

**Scope** Platform defaults, external configuration and logical instance names in Dvp.

## Context and constraints

A board may move the tested timer from TIM2 to TIM3 while keeping the communication port. Other settings apply across procedures. The procedure and its callbacks need stable symbols across these changes.

## Alternatives considered

Naming instances after hardware would couple procedure source to each board. Replacing the entire platform configuration would make a timer change depend on copying USB settings. Recursively merging nested fields could retain pins or interrupt settings from the previous peripheral.

## Decision and rationale

Resolve platform defaults first. Replace the selected procedure configuration and the communication configuration independently when an external file supplies them. Combine common settings by module name, replacing each supplied module as a unit. Reject module ownership conflicts across sections.

Bind the single tested instance as `Dut` and the single communication instance as `Io` before generation. The same callback and method references then apply to every physical mapping.

## Consequences and reconsideration

A replacement must supply all required fields in its section. Passing a common entry such as `Remap` to FDGEN only has a hardware effect when the backend consumes it. Reconsider the one-instance convention if a procedure needs to compare two instances or use the same module for communication and verification.

## Evidence and related records

See [configuration sections](../Configuration.md#configuration-sections), the [resolver](@${fdBase}$@/Dvp/FdDrvCfg.py), [Host defaults](@${fdBase}$@/Dvp/platform/host/FdDrvCfg.py), [STM32 defaults](@${fdBase}$@/Dvp/platform/stm32/FdDrvCfg.py) and [driver dispatch](../../fdlib/driver/adr/DriverDispatch.md).

# Synchronize observations at READY

**Status** Accepted

**Scope** Dvp byte transports, procedure lifecycle and PC acceptance.

## Context and constraints

One operation may require several measurements in the same state. The DUT has limited storage. The operator may need time to observe a signal. An interrupted advance can leave execution uncertain.

## Alternatives considered

Advancing on each expectation could change the state before the remaining observations. A runtime transport table would add indirection without a need to switch links in a session. A count requires the procedure to know its batch size up front. Automatic retries risk executing a second operation when only the response was lost.

## Decision and rationale

The operator starts or resets the DUT before each session. The verifier connects to a running endpoint. This keeps procedure selection, process lifetime and firmware deployment separate from protocol evaluation. Select a concrete transport type at compile time. Call FdDrv_Init directly and wrap the generated Usbxch instance on all platforms. Reserve standard streams for diagnostics such as Host stub logs. Dvp binds one [SysTick handler](../../fdlib/driver/Drv.md#systick) to supply elapsed milliseconds. The same startup and shutdown calls apply to every procedure on both platforms. Timer measurements use the shared driver delay. The tick producer runs independently, including during command waits. Driver generation owns platform setup and device-specific dependencies. Direct USART register access duplicated peripheral ownership in the verifier and bypassed the driver interface. This avoids a runtime registry and keeps the framing code independent of board resources. Share bounded LF framing above it. The DUT emits expectations followed by READY and waits in foreground. The PC accepts external observations or a raw reading carried in RANGE, evaluates the batch and advances once. This lets the same verifier handle a supplied sample and manual readings. The DUT owns cleanup. END indicates execution completion and the PC independently determines the outcome.

## Consequences and reconsideration

Usbxch currently shares one backend per process or device. When this carries control messages, the [USB procedure](../Usb.md) checks the same stream in place. Independent payload tests require a separate control path. The session needs a fresh start after loss of synchronization. Abort is cooperative and the local wait deadline depends on the target clock. Procedures with hazardous outputs require independent protection. Revisit synchronization if a procedure needs immediate preemption, guaranteed recovery or continuous acquisition.

## Evidence and related records

See the [wire contract](../Protocol.md), [DUT implementation](@${fdBase}$@/Dvp/Dvp.cpp), [verifier tests](@${fdBase}$@/Dvp/test_verify.py) and [target isolation](Isolation.md).

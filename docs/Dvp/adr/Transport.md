# Keep ASCII framing and timed I/O in the shared application

**Status** Accepted

**Scope** Dvp transport selection, byte transfers, parsing and timeout ownership.

## Context and constraints

A single command can span several reads. A single read can also expose more than one command. Host sockets and embedded USB differ in buffering and progress, while clients expect identical commands and reports.

## Alternatives considered

Implementing line reads and blocking transfers in each transport would duplicate delimiter handling and timeout rules. A blocking line read in the foreground loop would prevent procedure polling while a client is idle. A local clock per backend could diverge from driver delays.

## Decision and rationale

Select one source at build time to implement `Io_Init`, `Io_Flush`, `Io_Available`, `Io_Write` and `Io_Read`. Keep the incremental ASCII parser, reporting, blocking transfers and delimiter reads in Dvp. Advance through buffers by the actual transfer count. A delimiter read consumes the delimiter and leaves the next line available.

Start the generated SysTick producer before transport initialization. The shared helpers use elapsed driver milliseconds so they follow the same time source as driver operations.

## Consequences and reconsideration

The helpers poll and can only check deadlines between primitive calls. A blocking backend can exceed the requested timeout. A short report write can leave a partial line, and flushing cannot establish peer receipt. The receive buffer limits commands independently of the PC reply limit. Disconnect does not clear the shared parser or stop a procedure. Revisit the primitive contract if a transport needs cancellation or a hard deadline.

## Evidence and related records

See the [transport contract](../Protocol.md#transport-and-timeouts), [I/O declarations](@${fdBase}$@/Dvp/Dvp.h), [shared helpers](@${fdBase}$@/Dvp/Dvp.cpp), [Usbxch adapter](@${fdBase}$@/Dvp/Io.cpp) and [tick ownership](../../fdlib/driver/adr/Tick.md).

# Usbxch byte exchange

Usbxch provides a bidirectional byte stream. The caller owns message framing, retries and reconnect policy. A successful write reports local progress. It cannot establish that the peer received or processed a message.

Configure `usbxch.instances` with a named instance. The examples use `Link`. Check [host socket behavior](Host/Host.md#usbxch) and [STM32 ring sizing](STM32/STM32.md#usbxch) before selecting transfer sizes. The generated instances share backend resources, so distinct names alone do not establish independent connections.

## Types and macros

[Usbxch.h](@${fdBase}$@/fdlib/driver/Usbxch.h) declares `FdUsbxchHandle` for transfer state and `FdUsbxchFlags` for configuration, suspension and TX activity. Leave these fields to the backend. `FdUsbxchInst` is the runtime ID type and `FdUsbxchInst_Count` is the instance count. `FdUsbxchInst_Handle(Link)` and `FdUsbxch_Handle(FdUsbxchInst_Link)` return pointers. `Fd::Link::Handle()` returns a reference.

## Methods

Every operation below is an [instance method](Driver.md#method-kinds). For example, `FdUsbxch_Link_Update(&Link)`, `FdUsbxchInst_Update(Link)`, `FdUsbxch_Update(FdUsbxchInst_Link)` and `Fd::Link::Update()` select the same operation. `Fd::Link` aliases `Fd::Usbxch<FdUsbxchInst_Link>`.


| Purpose | [Usbxch.h](@${fdBase}$@/fdlib/driver/Usbxch.h) operations via `Fd::Link` | Contract |
|---|---|---|
| Start and observe | `Init()`, `Connected()` | Initialize once after [Drv](Drv.md). Connection state is a snapshot. Init has no status return. |
| Transmit | `WriteAvailable()`, `Write(data, length)` | Treat availability as advisory. Advance by the returned byte count only. Retain the suffix on a short write. |
| Service output | `Update()`, `Flush()` | Call Update regularly. Flush requests progress where supported. Neither operation acknowledges peer delivery. |
| Copy input | `ReadAvailable()`, `Read(data, length)` | Supply writable storage. Process only the returned byte count. Zero indicates no delivered bytes and does not distinguish all failure causes. |
| Borrow input | `ReadReserve`, `ReadCommit` | [Consume two FIFO spans](#borrowed-input). Use a single reader. |
| Discard queued data | `Clear()` | Finish outstanding reads first. [Backend behavior](#reset-and-recovery) differs. |

## Events

There are no public Usbxch events. The common generator emits `FdUsbxchInst_Event` for [symbol construction](Driver.md#binding-events), but no consumer callback is declared. Poll the methods above. USB class callbacks belong to the backend.

## Sending incrementally

Keep one writer responsible for stream order. Preserve the buffer and offset between calls. Bound the requested chunk by the remaining length and by the local capacity. A stalled connection requires a caller-defined retry or discard policy.

```cpp
#include "Usbxch.h"

size_t SendStep(const unsigned char* bytes, size_t remaining) {
    Fd::Link::Update();
    if (!remaining || !Fd::Link::Connected()) return 0;
    uint32_t chunk = Fd::Link::WriteAvailable();
    if (chunk > UINT16_MAX) chunk = UINT16_MAX;
    if (chunk > remaining) chunk = static_cast<uint32_t>(remaining);
    return chunk ? Fd::Link::Write(bytes, chunk) : 0;
}
```

The caller advances its pointer by the result and continues servicing Update after the last write. This example bounds the request size. It does not guarantee a bounded execution time for a socket write.

## Borrowed input

1. Pass addresses of two `void*` pointers and two `uint16_t` counts to ReadReserve. On false, ignore all outputs.
2. Process the first span then the second. Skip zero-length spans. Treat both as borrowed, read-only storage. Sum the counts in `size_t`.
3. Commit only bytes from the reservation and check the boolean result. Treat pointers as expired after commit. Avoid another reserve, copying Read or Clear while holding spans.
4. For portable behavior consume the entire reservation before one commit. If processing must pause, retain the spans and cursor until finished, or use bounded copying reads. The host backend does not reliably reoffer a partially committed suffix.

## Reset and recovery

Treat Clear and Flush as backend-specific operations. Clear cannot retract bytes already delivered. On loss, decide whether to resume, discard or reestablish protocol state. If delivery is uncertain, avoid assuming exactly-once semantics. Serialize reset with both readers and writers.

## Verification

Exercise short writes, zero progress, split input with either span empty, invalid commit lengths, full receive buffers, Clear during transmission and reconnect with unconfirmed bytes. Compare exact stream order. [C ring tests](@${fdBase}$@/test/fd/test_cring.cpp) cover the underlying container separately from endpoint and socket behavior.

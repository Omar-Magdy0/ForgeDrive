# Usbxch

Usbxch provides a bidirectional byte stream. The caller owns message framing, retries and reconnect policy. A successful write reports local progress. It cannot establish that the peer received or processed a message.

Configure `Usbxch.instances` with a named instance. The examples use `Link`. Check [host socket behavior](Host/Host.md#usbxch) and [STM32 ring sizing](STM32/STM32.md#usbxch) before selecting transfer sizes. The generated instances share backend resources, so distinct names alone do not establish independent connections.

## Types and macros

[Usbxch.h](@${fdBase}$@/fdlib/driver/Usbxch.h) declares `FdUsbxchHandle` for transfer state and `FdUsbxchFlags` for configuration, suspension and TX activity. Leave these fields to the backend. `FdUsbxchInst` is the runtime ID type and `FdUsbxchInst_Count` is the instance count. `FdUsbxchInst_Handle(Link)` and `FdUsbxch_Handle(FdUsbxchInst_Link)` return pointers. `Fd::Link::Handle()` returns a reference.

## Methods

Every operation below is an [instance method](index.md#method-kinds). For example, `FdUsbxch_Link_Update(&Link)`, `FdUsbxchInst_Update(Link)`, `FdUsbxch_Update(FdUsbxchInst_Link)` and `Fd::Link::Update()` select the same operation. `Fd::Link` aliases `Fd::Usbxch<FdUsbxchInst_Link>`.


| Purpose | [Usbxch.h](@${fdBase}$@/fdlib/driver/Usbxch.h) operations via `Fd::Link` | Contract |
|---|---|---|
| Start and observe | `Init()`, `Connected()` | Initialize once after [Drv](Drv.md). Connection state is a snapshot. Init has no status return. |
| Transmit | `WriteAvailable()`, `Write(data, length)` | Treat availability as advisory. Advance by the returned byte count only. Retain the suffix on a short write. |
| Service output | `Update()`, `Flush()` | Call Update regularly. Flush requests progress where supported. Neither operation acknowledges peer delivery. |
| Copy input | `ReadAvailable()`, `Read(data, length)` | Supply writable storage. Process only the returned byte count. Zero indicates no delivered bytes and does not distinguish all failure causes. |
| Borrow input | `ReadReserve`, `ReadCommit` | [Consume two FIFO spans](#borrowed-input). Use a single reader. |
| Discard queued data | `Clear()` | Finish outstanding reads first. [Backend behavior](#reset-and-recovery) differs. |

## Events

There are no public Usbxch events. The common generator emits `FdUsbxchInst_Event` for [symbol construction](index.md#binding-events), but no consumer callback is declared. Poll the methods above. USB class callbacks belong to the backend.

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
4. A partial commit consumes only the prefix. Reserve again to see the unread suffix followed by newly buffered bytes. A zero commit consumes nothing. The driver checks current occupancy, so keep the commit within the original reservation even if more bytes arrive.

## Reset and recovery

Treat Clear and Flush as backend-specific operations. Clear cannot retract bytes already delivered. On loss, decide whether to resume, discard or reestablish protocol state. If delivery is uncertain, avoid assuming exactly-once semantics. Serialize reset with both readers and writers.

## USB host and STM32 WinUSB binding

The desktop libusb client requests automatic kernel-driver detachment. If libusb returns `LIBUSB_ERROR_NOT_SUPPORTED`, the client proceeds to claim the interface. Other detach errors and claim failures close the handle and fail the connection. [libusb device API](https://libusb.sourceforge.io/api-1.0/group__libusb__dev.html)

FDGEN enables user strings in the STM32 USB configuration. The XCH class supplies static Microsoft OS 1.0 descriptors for interface 0. The USB core limits the string response to `wLength` and the class applies the same limit to vendor reads. [Microsoft WinUSB installation](https://learn.microsoft.com/en-us/windows-hardware/drivers/usbcon/automatic-installation-of-winusb)

| bmRequestType | bRequest | wValue | wIndex | Full response |
|---|---|---|---|---|
| 0x80 | 0x06 | 0x03EE | 0 | 18 bytes with `MSFT100` and vendor code 0x20 |
| 0xC0 | 0x20 | 0 | 4 | 40 bytes with compatible ID `WINUSB` |
| 0xC1 | 0x20 | 0 | 5 | 142 bytes with one `DeviceInterfaceGUID` property |

The property is a UTF-16LE REG_SZ with a 40-byte name and a 78-byte value, each including its terminator. The stable interface GUID is `{F8524FE9-E338-49B2-B5FB-7B8E5F46EFFB}`.

### Windows hardware verification

1. Connect a board running USBXCH firmware to a clean Windows 10 or 11 system with no prior installation for its USB identity. Skip Zadig and manual driver installation.
2. In Device Manager, match the configured VID and PID. Check that the service is `WinUSB` and Driver Details lists `winusb.sys`.
3. Open the device with libusb and claim interface 0. Send a known request over bulk OUT 0x01 and compare the response on bulk IN 0x81 with the expected bytes for the running firmware.
4. Unplug the board, close the stale handle and reconnect. Rediscover the device, reopen it, claim interface 0 and repeat the exchange. Record the Windows build, firmware revision, driver and transfer results.

## Verification

Exercise short writes, zero progress, split input with either span empty, invalid commit lengths, full receive buffers, Clear during transmission and reconnect with unconfirmed bytes. Compare exact stream order. [C ring tests](@${fdBase}$@/fdlib/test/fd/test_cring.cpp) cover the underlying container separately from endpoint and socket behavior.

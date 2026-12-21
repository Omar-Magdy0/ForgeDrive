# Ownership and concurrency

Trace [Sys.cpp](../ForgeDriveMC/PmsmControl/Sys.cpp), [Daq.tpp](../fdlib/middleware/Daq/Daq.tpp) and [AbfTx.h](../ForgeDriveMC/PmsmControl/AbfTx.h) together when changing scheduling or buffers.

| Resource | Writer or owner | Handoff |
| --- | --- | --- |
| PWM samples | Sync scan callback | One Push publishes the whole tuple to lcom |
| XMC samples | XMC timer callback | Separate ring with the same single-consumer contract |
| Active batch | lcom through Process | Retain the reservation through incremental calls until every channel is encoded |
| Framed output | Transmit state in lcom | Resume at the unsent offset until the transport accepts all bytes |
| PWM rate transition | Configuration path and lcom | Pause pushes, drain old samples, apply the new rate, then resume |

## Review a shared-state change

- Identify the writer and reader in each execution context. A second diagnostic consumer needs its own handoff. Advancing the same tail would release samples still in use.
- Preserve release publication of head after all writes and acquire observation before reads. Tail publication and observation protect reuse in the other direction. Keep the counter and head snapshot coherent. Never mix manual commits with an active codec reservation.
- Use [AtomicGuard](../fdlib/fd/Atomic.h) for short coupled updates. The [host driver](../fdlib/driver/host/Drv.cpp) uses a recursive mutex. STM32 restores the saved interrupt mask on exit. A guard only coordinates participating host threads. Check readers as well as writers when a pair such as d/q must be coherent.
- Keep blocking I/O outside critical sections. ABF mutates payload data during framing. Reframing pending bytes or reusing their storage on a short write corrupts the transfer.

## Failure probes

Stall transmission mid-frame, wrap the ring while a reservation is live, then resume. Verify exact byte order, channel alignment and forward progress. Repeat with a rate change while the ring is full. Check that the old batch drains before the new Sync and that missed samples remain visible as a discontinuity where the counter tracks them.

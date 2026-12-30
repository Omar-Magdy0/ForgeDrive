# Acquisition and communication

[Sys.h](@${fdBase}$@/ForgeDriveMC/PmsmControl/Sys.h) defines two independent streams. [Sys.cpp](@${fdBase}$@/ForgeDriveMC/PmsmControl/Sys.cpp) pushes after each loop, including idle and early returns. A row records controller state at callback completion. A retained value may describe an earlier scan.

| Stream and channel | Signal | Format | Physical conversion |
| --- | --- | --- | --- |
| 0:0 Cd | d current | int16 | raw × 50 / 32768 A |
| 0:1 Cq | q current | int16 | raw × 50 / 32768 A |
| 0:2 Vd | d command | int16 | raw × 60 / 32768 V |
| 0:3 Vq | q command | int16 | raw × 60 / 32768 V |
| 0:4 ETheta | electrical angle | int16 | raw × 2π / 32768 rad |
| 1:0 Vbus | last FOC bus value | int16 | raw × 60 / 32768 V |
| 1:1 Theta | mechanical position | int32 | raw × 2π / 2³¹ rad |
| 1:2 Omega | mechanical speed | int32 | raw × 2π / 32768 rad/s |

All offsets are zero and all channels use delta compression. [ForgeTool decoding](@${fdBase}$@/ForgeTool/DaqTool.cpp) uses signed fractions. ETheta can differ from RPC by one turn because RPC masks phase to 15 bits. Theta narrows the controller's 64-bit multi-turn state to 32 bits. Use GetMechTele for accumulated angle. Vbus comes from an unsigned controller field but the channel is signed. The scales reflect [this board](Configuration.md).

```mermaid
flowchart LR
  P[PWM scan] --> R[256 PWM slots]
  X[XMC timer] --> S[128 XMC slots]
  R --> L[lcom codec processing]
  S --> L
  U[USB or Host TCP] --> A[ABF reader]
  A --> B[RPC dispatch]
  B --> T[Shared transmit state]
  L --> T
  T --> U
```

PWM uses an explicit counter and XMC uses the codec counter. At 20 kHz and 4 kHz the signal payload before compression is 200 and 40 kB/s respectively. At 40 kHz PWM alone produces 400 kB/s. These figures exclude counters and protocol overhead. The rings hold about 12.8 and 32 ms at startup, with PWM falling to 6.4 ms at maximum rate. PWM storage includes four counter bytes per slot.

## Ownership and concurrency

Trace [Sys.cpp](@${fdBase}$@/ForgeDriveMC/PmsmControl/Sys.cpp), [Daq.tpp](@${fdBase}$@/fdlib/middleware/Daq/Daq.tpp) and [AbfTx.h](@${fdBase}$@/ForgeDriveMC/PmsmControl/AbfTx.h) together when changing scheduling or buffers.

| Resource | Writer or owner | Handoff |
| --- | --- | --- |
| PWM samples | Sync scan callback | One Push publishes the whole tuple to lcom |
| XMC samples | XMC timer callback | Separate ring with the same single-consumer contract |
| Active batch | lcom through Process | Retain the reservation through incremental calls until every channel is encoded |
| Framed output | Transmit state in lcom | Resume at the unsent offset until the transport accepts all bytes |
| PWM rate transition | Configuration path and lcom | Reconfigure MC3P, suppress pushes, drain old samples, update codec rate, then resume |

## Drain and backpressure

The connected task resumes outgoing bytes before reading. It retains both receive spans until consumed, including across a blocked reply. RPC and DAQ share one framed transmit buffer. A stalled write stops further codec work. A codec or framing error sets daqError and stops draining. The application does not check individual Push returns.

DrainDaq budgets up to 12 processing attempts per pass. A call may return None while waiting for samples. Two consecutive idle results, a pending write or an error end the pass early. PWM targets 64 rows per batch to cover the 40 kHz maximum with five channels and six alternating attempts per pass. XMC targets 32 rows. Both retain the 2 ms partial-batch timeout.

A rate change updates MC3P first. The scan counter advances while publication is suppressed. The communication task waits until queued PWM rows drain before changing the codec rate. Use synchronization information and counter gaps when comparing streams. See the [DAQ contract](../fdlib/middleware/Daq.md) and [desktop integration](../ForgeTool/index.md).

## Discovery

GetRegistry reports two streams. GetStream returns the descriptor for the stream nibble. GetChannel checks both indices. StreamSync requests synchronization for one stream. Invalid IDs return DAQ errors in the response.

[Fdmc.proto](@${fdBase}$@/ForgeDriveMC/Fdmc/Fdmc.proto) imports services for [registry generation](CodeGeneration.md#rpc-registry-and-test-fixtures). The [StreamSync handler](@${fdBase}$@/ForgeDriveMC/PmsmControl/FdmcRpcDef.cpp) checks the packed byte range, extracts the stream and indexes the codec by that stream. It ignores the channel nibble. Thus 0x02 requests PWM and 0x10 requests XMC. Test an out-of-range stream and a value above 255 as well as valid requests. Distinguish dispatch success from the returned DAQ error.

### Failure probes

Stall transmission mid-frame, wrap the ring while a reservation is live, then resume. Verify exact byte order, channel alignment and forward progress. Repeat with a rate change while the ring is full. Check that the old batch drains before the new Sync and that missed samples remain visible as a discontinuity where the counter tracks them.


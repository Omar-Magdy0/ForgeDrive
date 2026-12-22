# DAQ codec

The DAQ codec captures synchronized channels at a common rate. A producer pushes one tuple per sample tick. A consumer encodes one channel at a time into a caller-owned buffer. Each complete DAQ payload in ABF carries exactly one Sync or Samples block.

## API navigation

| Operation | Declaration | Contract |
|---|---|---|
| Describe a stream | [DaqTypes.h](@${fdBase}$@/fdlib/middleware/Daq/DaqTypes.h) — `Daq::StreamInfo`, `Daq::ChannelInfo`, `Daq::Width`, `Daq::Supports` | [Registry lifetime and supported combinations](#add-a-stream). Validate the format before using Width. |
| Address a channel | [DaqTypes.h](@${fdBase}$@/fdlib/middleware/Daq/DaqTypes.h) — `Daq::DaqMakeId`, `Daq::DaqIsValidId`, `Daq::DaqGetStreamId`, `Daq::DaqGetChannelId` | [Discovery](#discovery-and-wire-format). ID validity checks the byte range only. |
| Capture and reserve | [Daq.h](@${fdBase}$@/fdlib/middleware/Daq/Daq.h) — `Daq::StreamCodec`, `Sample`, `Push`, `Reserve`, `Channel`, `Commit` | [Single producer and single consumer](#producer-and-consumer-contract) |
| Encode | [Daq.h](@${fdBase}$@/fdlib/middleware/Daq/Daq.h) — `Daq::CodecConfig`, `Daq::Payload`, `Daq::CodecEvent`, `Process` | [Batch sizing](#batch-selection) and [output ownership](#handle-each-event) |
| Receive | [DaqDecoder.h](@${fdBase}$@/fdlib/middleware/Daq/DaqDecoder.h) — `Daq::StreamDecoder::Configure`, `Decode`, `SampleBits` | [Storage and publication](#using-the-production-decoder) |
| Monitor and recover | [DaqDecoder.h](@${fdBase}$@/fdlib/middleware/Daq/DaqDecoder.h) — `Synced`, `Rate`, `NextCounter`, `FirstCounter`, `Count`, `TransportLost`, `Stats` | [Loss handling](#receiver-recovery). Use timing while synchronized and batch accessors upon Complete. |

The [template implementation](../../../fdlib/middleware/Daq/Daq.tpp) owns typed storage and publication. [Shared encoding](@${fdBase}$@/fdlib/middleware/Daq/Daq.cpp) handles batch policy and compression. The codec uses fixed storage and caller buffers without heap allocation. The [storage decision](../../Decisions/002-Storage.md) and [wire decision](../../Decisions/003-Framing.md) explain the boundaries.

## Add a stream

Define the channel array and registry at namespace scope. The array order determines the channel addresses and tuple element types. A stream's index in the registry determines its stream address. Keep both arrays alive for the lifetime of the codec.

{% raw %}
```cpp
#include "Daq.h"

inline constexpr DaqChannel channels[] = {
    {"current", "A", 0.01f, 0.0f, DaqComp_Delta, DaqFormat_Int16},
    {"position", "tick", 1.0f, 0.0f, DaqComp_Dod, DaqFormat_Uint32},
};
inline constexpr Daq::StreamInfo registry[] = {{{"axis"}, channels}};
using Axis = Daq::StreamCodec<registry, 0, 65>;
inline Axis axis(Daq::CodecConfig{32, 64, 2});

bool InitAxis() { return axis.SetSampleRate(20000); }

bool Capture(int16_t current, uint32_t position, uint32_t tick) {
  return axis.Push({current, position}, tick);
}

inline unsigned char bytes[Daq::MaxPayload];
inline Daq::Payload payload(bytes, sizeof bytes);

// Call again only after the previous FullFrame has been accepted or copied.
Daq::CodecEvent PollAxis(uint32_t now_ms) {
  return axis.Process(now_ms, payload);
}
```
{% endraw %}

Call `InitAxis()` successfully before enabling capture. This example stores 64 usable sample ticks in 65 slots. Its sample arrays occupy 390 bytes, plus codec state and any alignment padding. The 254-byte output buffer can be shared across streams.

`StreamInfo` derives the channel count. `Axis::Sample` is an `etl::tuple<int16_t, uint32_t>`. Each tuple element has a separate typed array. The producer writes every channel at the same index before publishing the new head. There is one head and one tail per stream.

| Registry format | C++ type | Allowed compression |
|---|---|---|
| Int16, Uint16 | `int16_t`, `uint16_t` | None, Delta, Dod |
| Int32, Uint32 | `int32_t`, `uint32_t` | None, Delta, Dod |
| Float32 | 32-bit IEEE-754 `float` | None, Xor |

The codec preserves raw sample bits. Scale, offset and units are discovery metadata. Unsupported combinations, including integer Xor and floating-point Delta or Dod, fail at compile time.

## Producer and consumer contract

Use exactly one producer and one consumer per codec. Keep encoding, ABF framing and transport calls out of the sampling interrupt. The producer publishes the head with release ordering after writing every field. The consumer acquires the head and releases slots through the tail. The producer acquires the tail before reuse. Check the selected atomic backend before relying on interrupt-context behavior.

| Operation | Contract |
|---|---|
| `Push(sample, counter)` | Supply an unsigned 32-bit tick in this stream's sample domain. Returns false on rejection. |
| `Push(sample)` | Starts at zero and advances on every attempt. After an explicit counter, the next implicit tick is that counter plus one. |
| `Dropped()` | Counts rejected pushes. Skipped external ticks and periods when capture is paused do not increment it. |
| `Size()` | Returns queued ticks, including a batch still being encoded. |
| `Process(now_ms, out)` | Clears the output and returns one event. Use a wrapping unsigned millisecond clock. |
| `ForceSync()` | Consumer request for a Sync before the next batch. It does not interrupt an active batch. |
| `SetSampleRate(hz)` | Call with both contexts quiescent. Rejects zero, queued data or an active batch. Success requests a fresh seed and Sync. |

For manual consumption, `Reserve(i1,c1,i2,c2)` returns two index/count pairs in FIFO order. Read each span through `Channel<Ch>()`, then `Commit(count)` once for all channels. Commit only a reserved prefix. **Do not manually commit while Process owns a reservation.** The producer may reuse released slots immediately.

### Batch selection

| Configuration | Default | Effect |
|---|---:|---|
| `samplesPerBlock` | 32 | Requested ticks per channel, from 1 through 64 |
| `blocksPerSync` | 64 | Successful Samples blocks between periodic Sync requests. Zero disables periodic Sync. |
| `maxLatency_ms` | 2 | Time from the first observation of a partial batch. Zero allows immediate partial batches. |

The effective target is the minimum of the requested count, usable ring slots and `floor((min(out.capacity(), 254) - 3) / widestChannelBytes)`. The buffer must also fit each required Sync. Keep its capacity constant across calls. A smaller buffer cannot shrink an active batch.

The consumer snapshots the published head and newest counter together under `Fd::AtomicGuard`. For a nonempty snapshot, the oldest tick is `lastCounter - (available - 1)` modulo 2³². This calculation uses the entire queue before clipping. The chosen spans stay reserved until the last channel's payload is produced.

### Handle each event

- **None** means no data or a partial batch still waiting. Yield to other work.
- **FullFrame** transfers the complete payload to the caller. Frame it once with `AbfId_DaqCodec`. The codec has already advanced its sequence and may have committed the batch.
- **Error** leaves the output empty and the samples unconsumed. Check the rate, requested count and buffer capacity before retrying.

`Abf_Write` modifies the payload in place. Retain the encoded header, body and first unsent offset across short or blocked writes. Finish that frame before reusing the buffer for any stream or RPC reply. See [Abf.c](../../../fdlib/middleware/Abf.c).

### Overflow and rate changes

A full ring or a nonconsecutive tick arriving while data is queued starts a drain. The producer rejects all attempts until the ring is empty, even if individual slots become free. This keeps queued ticks consecutive without storing per-sample counters. A new run whose first tick differs from the expected tick causes a fresh Sync.

To change rates, pause capture, finish pending writes and drain old samples through the final channel. Call `SetSampleRate` and resume only on success. The next Sync carries the new rate. Counter and sequence arithmetic wrap independently.

## Discovery and wire format

Use the [DAQ service](../../../fdlib/middleware/Daq/Daq.proto) over [RPC](Rpc.md) to discover the layout before decoding. Stream and channel indices are consecutive and zero-based, with up to 16 of each. Validate the full RPC ID before narrowing it to eight bits.

1. Call `GetRegistry` (8000) for `streamCount`.
2. Call `GetStream` (8001) with `DaqMakeId(s, 0)` for each stream's name and channel count.
3. Call `GetChannel` (8002) with `DaqMakeId(s, c)` for each descriptor. Check the error and presence fields. Cache descriptors in channel order.

### Request a fresh Sync

[StreamSync](../../../fdlib/middleware/Daq/Daq.proto) (8003) takes a [DaqId](@${fdBase}$@/fdlib/middleware/generated/Daq.npb.h). Set `daqId` to `Daq::DaqMakeId(s, 0)` when requesting stream `s`. The receiver checks that the full unsigned value fits in one byte, extracts the stream from bits 7–4 and checks it against the registry. It ignores bits 3–0 for this stream-level operation.

| Request | Result |
|---|---|
| `{"daqId": 2}` (0x02) | Requests stream 0 even if channel 2 is absent. |
| `{"daqId": 16}` (0x10) | Requests stream 1. |
| `{"daqId": 256}` (0x100) | Rejected before narrowing. |

`StreamSyncRet.error` is `DaqError_InvalidStream` for an oversized ID or a stream absent from the registry. `DaqError_None` acknowledges a queued request. Repeated requests before the next batch coalesce. The current batch finishes normally. Wait for the actual Sync block on the DAQ service before resuming decoding. An idle stream sends it once the next batch is ready.

### Block header

ABF service **127** carries DAQ codec frames. [ABF](Abf.md) supplies a five-byte header and a payload of up to 254 bytes. The following offsets refer to the decoded payload. All multibyte fields are little-endian.

| Byte | Bits | Meaning |
|---|---|---|
| 0 | 7–4, 3–0 | Stream index, channel index |
| 1 | 7–6 | 0 Samples, 1 Sync, 2 and 3 reserved |
| 1 | 5–0 | Samples count minus one, or zero for Sync |
| 2 | 7–0 | Per-stream sequence, incremented modulo 256 for every block |

For example, `23 07 2A` starts eight samples for stream 2, channel 3 at sequence 42. `20 40 2B` starts a Sync for stream 2 at sequence 43.

### Sync

The channel nibble must be zero. Read a 32-bit first counter, a nonzero 32-bit rate in Hz, then the state for each channel in registry order. Each state field uses that channel's native width.

| Mode | State before the next tick |
|---|---|
| None | No fields |
| Delta | Previous sample |
| Dod | Previous sample followed by previous modular delta |
| Xor | Previous Float32 bit pattern, four bytes |

The example axis Sync occupies 21 bytes including the header. At startup, after a gap or after setting the rate, the first reserved sample seeds each predictor and its previous delta is zero. Sync consumes no ticks. The first sample still appears in Samples. Periodic and forced Sync preserve continuous predictor state and occur only at batch boundaries.

### Samples

All channels in a batch share the same first counter and count. Frames arrive in ascending channel order within each stream. Other streams may interleave.

Compute `rawBytes = count * channelWidthBytes`. Exclude the three-byte header when comparing lengths.

- A body of exactly `rawBytes` contains original sample bits. Advance predictors from these values even when compression fell back to raw.
- A shorter, nonempty body uses the discovered packing algorithm with Delta, Dod or Xor.
- Reject all other lengths. Equal-size compression always falls back to raw.

### Float32 XOR

Select `DaqComp_Xor` with `DaqFormat_Float32` in the channel descriptor. For each sample, read its IEEE-754 bits as an unsigned 32-bit word x. The encoder packs `x ^ previousBits` directly with the selected packer, skipping ZigZag. The decoder reconstructs `x = packedValue ^ previousBits`. Both sides update `previousBits = x` for every sample, including raw fallback. Sync carries the previous bits in little-endian order.

Repeated values produce zero, and small changes in low mantissa bits can fit many values per word. Large changes may trigger raw fallback. All operations preserve signed zero, subnormals, infinities and NaN payloads without floating-point arithmetic.

### Integer prediction

For width W, perform arithmetic modulo 2ᴡ. Given previous value p and previous delta dPrev, compute `d = x - p`. Delta encodes d. Dod encodes `d - dPrev`. Update p to x and dPrev to d after each real sample.

ZigZag maps residual r to an unsigned value z. Use unsigned 32-bit intermediates and mask M equal to `0xFFFF` or `0xFFFFFFFF`.

```text
z = ((r << 1) ^ (0u - (r >> (W - 1)))) & M
r = ((z >> 1) ^ (0u - (z & 1u))) & M
```

To reconstruct, use `d = r` for Delta or `d = (dPrev + r) & M` for Dod, then `x = (p + d) & M`. Interpret signedness only after reconstruction.

### Choosing a packer

The [schema](../../../fdlib/middleware/Daq/Daq.proto) defines `DaqChannel.packing` as field 7. Select it independently of `comp`. A raw channel (`DaqComp_None`) always sends original bits. Each predicted channel uses one declared packer with automatic raw fallback.

```cpp
inline constexpr DaqChannel packedChannels[] = {
    {"current", "A", 0.01f, 0.0f, DaqComp_Delta, DaqFormat_Int16, DaqPacking_BP},
    {"position", "tick", 1.0f, 0.0f, DaqComp_Dod, DaqFormat_Uint32, DaqPacking_Simple9},
    {"voltage", "V", 1.0f, 0.0f, DaqComp_Xor, DaqFormat_Float32, DaqPacking_Simple16},
};
```

| Schema value | Packing | Compressed body |
|---|---|---|
| 0 | Simple8b | 64-bit words, original default |
| 1 | BP | One width byte followed by a fixed-width bit stream |
| 2 | Simple9 | 32-bit words with uniform slots per word |
| 3 | Simple16 | 32-bit words with uniform or mixed slots per word |

There is no explicit version field in the block header. Omitting field 7 selects Simple-8b. Older readers can silently ignore this field, so upgrade receivers before enabling another mode. Rediscover descriptors after a registry change. Sync does not carry the packing choice. All modes preserve the three-byte DAQ header and use the same raw-length rule.

### Fixed-width block packing (BP)

The encoder finds the minimum number of bits needed by the largest unsigned residual in the channel block. It then replays the reserved samples and emits one width byte followed by the residuals in sample order, least significant bit first, without aligning individual values. The length is exactly `1 + ceil(count * bits / 8)` bytes. A single zero byte represents an all-zero block. Reject widths exceeding the native bit width, incorrect lengths and nonzero high padding bits. The encoder includes the width byte in the raw fallback decision.

### Simple-9 and Simple-16

Each little-endian word has a four-bit selector in bits 31–28. Values start at bit zero. The first fitting selector wins. Zero-fill all unused bits and final slots. Reject trailing words, invalid selectors and nonzero padding. If any unsigned residual exceeds 28 bits, encode the entire block raw.

Simple-9 selectors 0 through 8 use widths 1, 2, 3, 4, 5, 7, 9, 14 and 28 respectively. Each word holds `floor(28 / width)` values. Selectors 9 through 15 are invalid.

Simple-16 uses all sixteen selectors. The [shared layout table](@${fdBase}$@/fdlib/middleware/Daq/Packing.h) records the number of slots, base width and optional half-open slot range that receives one extra bit. For example, selector 1 encodes seven two-bit values followed by fourteen one-bit values. The layouts follow [Tables 3 and 4 of the published integer encoding comparison](https://www.mdpi.com/2072-4292/12/12/1983).

### Simple-8b packing

The selector occupies bits 63–60 of each word. Slots start at the least significant bit. The encoder selects the first row entry that fits the next values, allowing zero padding in the final word. Packing adds no DAQ header fields.

| Selector | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 9 | 10 | 11 | 12 | 13 | 14 | 15 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| Slots | 240 | 120 | 60 | 30 | 20 | 15 | 12 | 10 | 8 | 7 | 6 | 5 | 4 | 3 | 2 | 1 |
| Bits per value | 0 | 0 | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 | 10 | 12 | 15 | 20 | 30 | 60 |

Selectors 0 and 1 represent zeros. Decode only the declared real count. Reject nonzero padding, unused high bits, nonzero zero-run payloads, values exceeding the channel width, missing values and trailing words.

### Receiver recovery

Maintain independent state per stream. A valid Sync replaces the timebase, predictors and sequence expectation and resets the expected channel to zero. Require matching sequence, channel and batch count for Samples. Publish only after the final channel and then advance the counter by the shared count.

On a malformed block, sequence gap or reported loss, discard the incomplete batch and wait for a valid Sync. Invalidate all potentially affected streams if the transport cannot identify the lost stream. The [production decoder](@${fdBase}$@/fdlib/middleware/Daq/DaqDecoder.cpp) demonstrates these checks for one stream.

ABF's CRC covers the service ID, size and first MCOBS code. It does not protect the whole payload. Losing a multiple of 256 frames can also leave the expected sequence unchanged. Periodic Sync reanchors subsequent decoding but cannot repair earlier data.

## Using the production decoder

[StreamDecoder](@${fdBase}$@/fdlib/middleware/Daq/DaqDecoder.h) supports host and embedded use through a [single portable implementation](../../Decisions/004-Decoder.md). Compile [DaqDecoder.cpp](@${fdBase}$@/fdlib/middleware/Daq/DaqDecoder.cpp) with the generated nanopb headers. The core has no driver, ETL, USB or GUI dependency. Use one instance per stream and route decoded ABF service 127 payloads by their high address nibble.

The example below uses the two-channel axis registry defined above. The channel widths sum to six bytes per tick. A 64-tick buffer therefore requires 384 bytes.

```cpp
#include "DaqDecoder.h"

inline Daq::StreamDecoder receiver;
inline unsigned char batchBytes[64 * (2 + 4)];

bool InitReceiver() {
  return receiver.Configure(0, channels, 2, batchBytes, sizeof batchBytes);
}

void ReceiveAxis(const unsigned char* data, size_t length) {
  if (receiver.Decode(data, length) != Daq::DecodeEvent::Complete) return;
  for (size_t i = 0; i < receiver.Count(); ++i) {
    uint32_t tick = receiver.FirstCounter() + uint32_t(i);
    uint32_t currentBits, position;
    if (!receiver.SampleBits(0, i, currentBits) || !receiver.SampleBits(1, i, position)) return;
    // Consume the synchronized pair at tick before the next Decode call.
    (void)tick;
  }
}
```

Keep the descriptors and writable storage alive for the entire configuration. The input payload must be separate from the storage. Use a single consumer. Reconfiguration resets the decoder and statistics, including on failure. Check the return value before accepting frames.

Configure checks space for at least one tick. The storage requirement for uninterrupted decoding is the maximum expected batch count multiplied by the sum of channel widths. The decoder writes contiguous little-endian channel arrays directly into that buffer. Treat it as private scratch space. A failed frame can leave partial bytes in it. Only `Complete` makes samples readable through `SampleBits`, which returns zero-extended raw bits. Interpret signed values at the discovered width and use a bit-preserving copy for Float32.

| Decode event | Consumer action |
|---|---|
| Waiting | Ignore Samples until a valid Sync arrives. |
| Sync | Read the new rate and next counter. A Sync may also report a discontinuity through statistics. |
| Partial | Wait for the remaining channels. |
| Complete | Consume all channels before the next call, loss notification or reconfiguration. |
| Gap | A Samples sequence mismatch invalidated the stream. Wait for Sync. |
| Invalid | A malformed or misrouted payload invalidated the stream. Wait for Sync. |
| NoSpace | Increase storage or reduce the sender's batch size. Resume at Sync. |

Call `TransportLost()` for every potentially affected stream after a framing error. `Stats()` counts completed batches, unexpected sequences, counter discontinuities at Sync, malformed frames, transport loss notifications and interrupted partial batches. These counters measure incidents. One incident can affect several counters, and each can cover multiple lost ticks. Do not sum them to estimate missing samples.

## Verification

Run `tools/test.sh -R DAQ` from the repository root. The [codec tests](@${fdBase}$@/test/middleware/test_daq.cpp) exercise wrapped reservations, incremental progress, overflow, predictor round trips, packing and malformed input. For protocol changes, compare actual bytes against independent vectors as well as round trips. Verify that a missing channel prevents publication, a valid Sync restores decoding and raw fallback preserves the next predictor. See the [verification workflow](../../Verification.md).

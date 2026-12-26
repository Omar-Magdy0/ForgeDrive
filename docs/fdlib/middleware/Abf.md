# ABF byte framing

ABFv0 carries one service payload per frame on a byte stream. A zero byte marks the start of a frame. Encoding removes zeros from the rest of the frame, so a receiver can find the next boundary after lost bytes. The caller supplies storage, moves bytes and routes completed frames by service ID.

See [the ABF framing decision](adr/Abf.md) for the reasons behind service multiplexing, in-place encoding and header CRC coverage.

## API navigation

| Operation | Declaration | Contract |
|---|---|---|
| Encode | [Abf.h](@${fdBase}$@/fdlib/middleware/Abf.h) — `Abf_Write`, `AbfErr` | [Write in place](#write-a-frame) with a separate five-byte header. |
| Start or reset | [Abf.h](@${fdBase}$@/fdlib/middleware/Abf.h) — `Abf_InitReader`, `AbfReader`, `AbfReadState` | Discard partial progress and hunt for sync. |
| Consume fragments | [Abf.h](@${fdBase}$@/fdlib/middleware/Abf.h) — `Abf_Read`, `AbfRead`, `AbfReadEvent` | [Resume at the consumed count](#read-a-stream) after every event. |
| Route or inspect | [Abf.h](@${fdBase}$@/fdlib/middleware/Abf.h) — `Abf_HdrDecode`, `AbfHdr`, `AbfId`, `Crc8CalculateAutosar` | Header decoding extracts fields without validation. The CRC helper returns the raw result before [wire substitution](#wire-format). |

## Wire format

All fields are single bytes. A frame occupies `ABF_HDR_SZ + N` bytes, from 6 through 259. There is no trailing delimiter or version field.

| Offset | Field | Meaning |
|---|---|---|
| 0 | Sync | Always `00` in hex. All subsequent bytes are nonzero. |
| 1 | Service ID | 1–255. Defined IDs include [RPC](Rpc.md) (120), `AbfId_DaqStream` (121) and [DAQ codec](Daq.md) (127). |
| 2 | Size N | 1–254 (`ABF_MAX_PAYLOAD`), unchanged by encoding. |
| 3 | First MCOBS code | One plus the zero-based index of the first zero, or N + 1 if none. |
| 4 | Header CRC | CRC-8/AUTOSAR over offsets 1–3 in order. Transmit a zero result as `ff`. |
| 5 through 4 + N | Encoded payload | Replace each zero with the distance from its index to the next zero or to index N. Leave other bytes unchanged. |

The first code lives in the header so the payload needs no extra storage. To decode, subtract one from the first code. At each indicated index, read the distance, restore the zero and advance by that distance. Stop at N. A jump beyond N is invalid. The 254-byte limit keeps even N + 1 representable in one byte.

The [wire test](../../../fdlib/test/middleware/test_abf.c) uses this hexadecimal vector. The first code selects index 0. The following distances visit indices 2, 3, 5 and finally 6.

```text
plain                 00 80 00 00 ff 00
header          | encoded payload
00 78 06 01 1f  | 02 80 01 02 ff 01
```

**The CRC protects only the header fields above.** A changed payload byte can pass framing checks and produce different decoded data. Validate the service payload separately. Use `Abf_HdrDecode` for field order because the C structure declares size before ID.

## Write a frame

Check the original length before narrowing to `unsigned char`. Supply writable, non-overlapping header and payload regions. The [C implementation](../../../fdlib/middleware/Abf.c) returns `AbfErr_Unkown` for a zero ID or a size of 0 or 255 and leaves both regions intact.

```c
#include "Abf.h"

AbfErr PrepareRequest(unsigned char frame[9]) {
  unsigned char *body = frame + ABF_HDR_SZ;
  body[0] = 0x40;
  body[1] = 0x1f;
  body[2] = 1;
  body[3] = 0;
  return Abf_Write(frame, body, 4, AbfId_Rpc);
}
```

On `AbfErr_Ok`, send all nine bytes in order. This example carries the [RPC discovery request](Rpc.md#wire-format). Keep the encoded bytes intact until accepted or copied. After a short write, resume at the unsent byte. Encoding the same buffer again would treat the distance codes as data.

## Read a stream

Initialize one reader per stream. Keep its `AbfRead`, output buffer and capacity stable across fragments. The input chunk is borrowed for one call. Serialize access to each reader and its storage. The codec allocates no heap memory and performs no transport I/O.

```c
#include "Abf.h"

static AbfReader reader;
static unsigned char payload[ABF_MAX_PAYLOAD];
static AbfRead result = {.bBuf = payload, .bBufSz = sizeof payload};

void OnFrame(AbfHdr header, const unsigned char *data);
void OnError(AbfErr error);

void StartStream(void) { Abf_InitReader(&reader); }

void Receive(const unsigned char *data, uint16_t length) {
  while (length) {
    AbfReadEvent event = Abf_Read(&reader, data, length, &result);
    data += result.pos;
    length -= result.pos;
    if (event == AbfReadEvent_Frame)
      OnFrame(Abf_HdrDecode(result.hdr), result.bBuf);
    else if (event == AbfReadEvent_Err)
      OnError(result.err);
  }
}
```

Each call returns at most one event. `pos` counts bytes consumed from this call, including skipped noise. `AbfReadEvent_None` means the chunk is exhausted. A partial frame waits for more bytes without a timeout. Only `Frame` exposes a complete payload. Consume or copy exactly `header.sz` bytes before the next read.

## Recovery

| Condition | Error | Reader resumes at |
|---|---|---|
| Zero during header or payload | `AbfErr_InvalidHdr` or `AbfErr_PayloadIncomplete`, respectively | `ReadHdr` with the new sync already consumed |
| Header CRC mismatch or size 255 with valid CRC | `AbfErr_HdrCrc` or `AbfErr_InvalidHdr` | `HuntSync` |
| First or subsequent code overshoots N | `AbfErr_InvalidMcobs` | `HuntSync` |
| N exceeds `bBufSz` | `AbfErr_RxBufSz` | `HuntSync` |

Continue at `data + pos` on every error. Resetting unconditionally would lose an interrupting sync. Call `Abf_InitReader` when deliberately abandoning a stream, for example on reconnect.

## Verification

Run from the repository root using the [host workflow](../../Verification.md).

```sh
python3 tools/fd.py test debug --filter '^ABF |^DAQ retains an ABF frame'
```

[Catch2 registration](@${fdBase}$@/fdlib/test/middleware/test_ABFStream.cpp) runs the [C cases](../../../fdlib/test/middleware/test_abf.c) in `abf_tests`. Check byte-for-byte vectors, CRC substitution, invalid writes, all lengths, every split of the reference frame, empty reads, consumed counts, buffer bounds, independent readers, noise and recovery. The integrity case demonstrates undetected payload corruption. The [DAQ transport case](@${fdBase}$@/fdlib/test/middleware/test_daq.cpp) checks that blocked and partial writes preserve the pending frame.

# DAQ architecture and project decisions

Read the [DAQ guide](../docs/fdlib/middleware/Daq/README.md) for examples and wire details. Check the [schema](../fdlib/middleware/Daq/Daq.proto), [firmware callbacks](../ForgeDriveMC/PmsmControl/FdmcRpcDef.cpp) and [tests](../test/middleware/test_daq.cpp) before changing behavior.

## Ownership

- [Sys.h](../ForgeDriveMC/PmsmControl/Sys.h) owns the constexpr channel descriptors and stream order. The registry drives discovery and compile-time tuple types. Sampling rate belongs to runtime state.
- [Daq.h](../fdlib/middleware/Daq/Daq.h) and [Daq.tpp](../fdlib/middleware/Daq/Daq.tpp) own the typed, non-interleaved arrays and incremental stream codec. One producer publishes all channels together. One consumer holds a shared reservation until every channel is encoded.
- [Daq.cpp](../fdlib/middleware/Daq/Daq.cpp) contains common policy and encoding. [Packing.h](../fdlib/middleware/Daq/Packing.h) shares selector layouts with [DaqDecoder.cpp](../fdlib/middleware/Daq/DaqDecoder.cpp). The portable decoder uses caller-owned storage. Keep it independent of GUI and driver code.
- [DaqReceiver](../ForgeTool/Fdmc/DaqReceiver.cpp) handles desktop discovery, routing and loss notifications. The owner intentionally removed the temporary DAQ integration from [Fdmc.cpp](../ForgeTool/Fdmc/Fdmc.cpp) and its header after a stationary-value smoke check. Preserve that decision. A dedicated DAQ tool modeled on [FdrpcTool](../ForgeTool/FdrpcTool.h) is planned for plotting, channel selection and diagnostics. Treat this as future work. Check current dispatch before assuming a live GUI receiver exists.

## Protocol invariants

- Discovery is zero-based and count-based. A packed `DaqId.daqId` uses the high nibble for stream and low nibble for channel. Validate the full 32-bit input before narrowing. For stream-level requests, index by the extracted stream. For channel requests, validate both indices.
- The current `StreamSync` RPC (8003) takes `DaqId`. Earlier notes used a plain stream index. With the current handler, `0x02` selects PWM and `0x10` selects XMC. A successful reply queues a Sync for the next batch boundary.
- Keep one complete DAQ block per ABF payload, with no aggregation. The three-byte header contains packed address, type/count and per-stream sequence. All multibyte fields are little-endian. ABF service 127 allows 254 payload bytes. Its CRC protects framing fields only.
- Separate prediction from packing. Integer Delta and Dod use modular arithmetic and ZigZag. Float32 Xor preserves raw bits. Channel discovery selects Simple-8b by default, BP, Simple-9 or Simple-16. Packing details stay in the body. Send raw samples if compression fails to shrink the body, and preserve predictor continuity.
- Keep compression and transmission outside sampling interrupts. After overflow or a counter gap, reject pushes until queued data drains. Drain old-rate samples before changing rate. Sync describes predictor state before the next tick and consumes no sample.
- A completed payload transfers ownership to the caller. Preserve pending framed bytes across blocked and partial writes. ABF encoding mutates the payload in place. See [AbfTx.h](../ForgeDriveMC/PmsmControl/AbfTx.h).
- Publish decoded data only after all channels arrive. Invalidate incomplete batches on loss or malformed input and recover at a valid Sync. A sequence gap and a counter discontinuity are different observations. Losing a multiple of 256 frames can evade sequence checks.

## Regression checks

Use the owner's [test workflow](../AGENTS.md). Include the encoder and decoder headers explicitly in tests. The production decoder replaced the old test-only header with the same filename. Check wraparound, raw fallback followed by compressed data, counter and sequence wrap, malformed padding, interrupted batches, discovery and backpressure. Test both ends when changing the wire format. A stationary-value visual check establishes basic interoperability only. Measure sustained throughput and timing on hardware before making performance claims.

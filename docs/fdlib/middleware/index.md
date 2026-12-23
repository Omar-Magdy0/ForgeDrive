# fdlib middleware

A transport delivers a byte stream. ABF identifies frame boundaries and the service ID. The caller routes each decoded payload to the appropriate service and retains outgoing bytes until the transport accepts them.

| Module | Use it to | Start here |
|---|---|---|
| [ABF](Abf.md) | Encode frames in place and recover from interrupted reads | [Wire format](Abf.md#wire-format) and [stream reading](Abf.md#read-a-stream) |
| [RPC](Rpc.md) | Dispatch a request to a typed handler and correlate its reply | [Registry generation](Rpc.md#generate-a-registry) and [dispatch](Rpc.md#dispatch-a-request) |
| [DAQ](Daq.md) | Capture synchronized samples and decode channel batches | [Discovery](Daq.md#discovery-and-wire-format) and [recovery](Daq.md#receiver-recovery) |

For DAQ, use RPC over ABF service 120 to discover streams and channels. Route sample and synchronization blocks on service 127 to the decoder for the corresponding stream.

## Architecture decisions

- [ABF framing and multiplexing](adr/Abf.md)
- [Typed DAQ channel storage](adr/Storage.md)
- [DAQ packing and block framing](adr/Framing.md)
- [Portable DAQ decoder](adr/Decoder.md)

# fdlib middleware

A transport delivers a byte stream. ABF identifies frame boundaries and the service ID. The caller routes each decoded payload to the appropriate service and retains outgoing bytes until the transport accepts them.

| Module | Use it to | Start here |
|---|---|---|
| [ABF](Abf.md) | Encode frames in place and recover from interrupted reads | [Wire format](Abf.md#wire-format) and [stream reading](Abf.md#read-a-stream) |
| [RPC](Rpc.md) | Dispatch a request to a typed handler and correlate its reply | [Registry generation](Rpc.md#generate-a-registry) and [dispatch](Rpc.md#dispatch-a-request) |
| [FdDev](FdDev.md) | Identify a device and its RPC contract | [Schema lookup](FdDev.md#schema-lookup) |
| [DAQ](Daq.md) | Capture synchronized samples and decode channel batches | [Discovery](Daq.md#discovery-and-wire-format) and [recovery](Daq.md#receiver-recovery) |

For DAQ, use RPC over ABF service 120 to discover streams and channels. Route sample and synchronization blocks on service 127 to the decoder for the corresponding stream.

## Host utilities

| Module | Use it to | Start here |
|---|---|---|
| [RtPlot](../../middleware/utils/RtPlot.md) | Capture timestamped signals and publish display frames | [Acquisition time](../../middleware/utils/RtPlot.md#acquisition-time) |
| [RtPlot with Dear ImGui](../../middleware/utils/RtPlotImGui.md) | Display and navigate waveforms | [Integration](../../middleware/utils/RtPlotImGui.md#integration) |
| [HdfUtil](../../middleware/utils/HdfUtil.md) | Record typed signal batches | [Recording contract](../../middleware/utils/HdfUtil.md#recording-contract) |

## Architecture decisions

- [ABF framing and multiplexing](adr/Abf.md)
- [Typed DAQ channel storage](adr/Storage.md)
- [DAQ packing and block framing](adr/Framing.md)
- [Portable DAQ decoder](adr/Decoder.md)

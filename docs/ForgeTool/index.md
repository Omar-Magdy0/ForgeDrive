# ForgeTool integration

[ForgeTool](https://github.com/Omar-Magdy0/ForgeDrive/tree/main/ForgeTool) owns desktop connections and tool windows. Trace TCP or USB input to the [Fdmc dispatch](@${fdBase}$@/ForgeTool/Fdmc/Fdmc.cpp). It currently forwards RPC frames to the [RPC tool](@${fdBase}$@/ForgeTool/FdrpcTool.h).

## Schema and binding inputs

[Desktop CMake](@${fdBase}$@/ForgeTool/CMakeLists.txt) compiles the shared `Fdrpc.pb.cc` and `Daq.npb.c` bindings. After a shared schema change, [refresh the bindings](../CodeGeneration.md#shared-middleware-bindings) and rebuild ForgeTool.

The [RPC inspector](@${fdBase}$@/ForgeTool/FdrpcTool.h) loads service descriptors from source schemas at runtime. The [connection setup](@${fdBase}$@/ForgeTool/Fdmc/Fdmc.h) supplies `Fdmc.proto` and its import paths. Keep those schemas aligned with the connected firmware’s [RPC registry](../ForgeDriveMC/CodeGeneration.md#rpc-registry-and-test-fixtures).

## DAQ receiver boundary

The [build](@${fdBase}$@/ForgeTool/CMakeLists.txt) includes [DaqReceiver](@${fdBase}$@/ForgeTool/Fdmc/DaqReceiver.cpp). The receiver requests one descriptor at a time, sets the high request-ID bit, matches replies, and detects a pending request timeout after 3000 ms when polled. It configures per-stream decoders and routes incoming data by stream. See [DAQ](../fdlib/middleware/Daq.md) for the payload contract and [tests](@${fdBase}$@/fdlib/test/middleware/test_daq.cpp) for discovery and loss cases.

The earlier DAQ guide described automatic discovery and an active stream display. The temporary inline integration was removed after a stationary-value smoke check. Current Fdmc dispatch has no live DAQ route. A separate tool for plots and diagnostics is planned. Its lifecycle, request-ID coordination, retry controls and history storage remain open. Validate changing values and loss recovery over a real connection before claiming end-to-end coverage.

## Related decisions

- [Portable decoder](../fdlib/middleware/adr/Decoder.md)
- [Independent packing and framing](../fdlib/middleware/adr/Framing.md)
- [Compact, incremental ABF framing](../fdlib/middleware/adr/Abf.md)

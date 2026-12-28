# Share schemas and isolate RPC sessions

**Status** Accepted

**Scope** RPC discovery, invocation, replies and timeouts for a connected ForgeTool device.

## Context and constraints

The inspector, custom panels and automated clients can all address the same service. A request and its reply must agree on the method ID, request ID and message types. Device schemas may vary between sessions. A custom panel can know the schema in advance while a generic inspector needs runtime descriptors.

## Alternatives considered

Generated forms alone would require a desktop rebuild for every new service. A separate RPC client per panel would duplicate request tracking and need coordination across the same stream. A process-wide RPC client would couple independent devices and their schemas.

## Decision and rationale

ForgeTool retains dynamic schemas in one registry. Each schema owns its importer, descriptor pool and dynamic factory. The factory supports concurrent prototype lookup. Each session constructs its own messages and owns one outstanding call, request IDs, deadlines and completion callbacks.

FdrpcConnection owns the transport lease, receiver, ABF state and reply queue. Its control thread prepares and sends requests and polls replies. The receiver queues RPC frames and delivers DAQ samples to optional callbacks. Callback replacement synchronizes with delivery so a dashboard can detach before releasing its targets. GUI and MCP share the application control thread and operation history.

## Consequences and reconsideration

The desktop starts the session with the connection. Generic RPC remains available after dashboard closure. TCP and USB writes enqueue data through existing transport APIs. The standalone DAQ receiver retains its test-only encoder.

## Evidence and related records

- [FdrpcTool contract](../FdrpcTool.md) and [descriptor and call ownership](@${fdBase}$@/ForgeTool/FdrpcSession.h)
- [Frame routing](@${fdBase}$@/ForgeTool/FdrpcConnection.cpp) and [lookup fixture](@${fdBase}$@/ForgeTool/test/RpcLookup.cpp)
- [Device launchables](DeviceLaunchables.md), [MCP integration](McpIntegration.md) and [RPC wire format](../../fdlib/middleware/Rpc.md#wire-format)

# Route every device RPC through FdrpcTool

**Status** Accepted

**Scope** RPC discovery, invocation, replies and timeouts for a connected ForgeTool device.

## Context and constraints

The inspector, custom panels and automated clients can all address the same service. A request and its reply must agree on the method ID, request ID and message types. Device schemas may vary between sessions. A custom panel can know the schema in advance while a generic inspector needs runtime descriptors.

## Alternatives considered

Generated forms alone would require a desktop rebuild for every new service. A separate RPC client per panel would duplicate request tracking and need coordination across the same stream. A process-wide RPC client would couple independent devices and their schemas.

## Decision and rationale

Give each active device one FdrpcTool. All RPC operations must pass through that instance, including discovery and synchronization. It owns the service descriptors, method lookup, message construction, request IDs, outstanding call and reply matching. The launchable owns transport access and framing.

Load the device schema at runtime. Use reflection to populate editable arguments and a read-only return view. When the schema is known, a launchable may offer dedicated controls and domain validation. Those controls invoke the same FdrpcTool. This keeps a specialized interface compatible with generic inspection and MCP.

## Consequences and reconsideration

The current tool accepts one outstanding call per device. A second caller must wait or report a conflict. Direct calls keep their own argument and return messages so they preserve the inspector's edits. If concurrent requests become necessary, extend correlation inside FdrpcTool.

The desktop currently imports local files. Device-provided schemas require a discovery and compatibility contract before use. The standalone DAQ receiver still constructs its own discovery requests. Integrating it requires routing those operations through FdrpcTool and delivering their results to the receiver. Sample decoding remains a separate responsibility.

## Evidence and related records

- [FdrpcTool contract](../FdrpcTool.md) and [descriptor and call ownership](@${fdBase}$@/ForgeTool/FdrpcTool.h)
- [Frame routing](@${fdBase}$@/ForgeTool/Fdmc/Fdmc.cpp) and [lookup fixture](@${fdBase}$@/ForgeTool/test/RpcLookup.cpp)
- [Device launchables](DeviceLaunchables.md), [MCP integration](McpIntegration.md) and [RPC wire format](../../fdlib/middleware/Rpc.md#wire-format)

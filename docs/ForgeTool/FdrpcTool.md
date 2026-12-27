# FdrpcTool

**Every RPC operation for a connected device must go through its FdrpcTool.** This includes discovery, reads, writes, synchronization requests and calls from custom dashboards, MCP or background tools. The launchable owns transport access and frame routing. FdrpcTool owns the RPC conversation. See the [ownership decision](adr/RpcOwnership.md).

## Runtime schema loading

The [FdrpcTool constructor](@${fdBase}$@/ForgeTool/FdrpcTool.h) takes the application, a list of import roots and a root schema file. It maps the roots into a protobuf `DiskSourceTree`, imports the file and recursively visits its dependencies. `CollectServices` visits each file once. The resulting service descriptors drive both the inspector and method lookup.

[LaunchFdmc](@${fdBase}$@/ForgeTool/Fdmc/Fdmc.h) currently supplies [Fdmc.proto](@${fdBase}$@/ForgeDriveMC/Fdmc/Fdmc.proto) and the application, Fdrpc, DAQ and system protobuf import directories. The imported [Daq.proto](@${fdBase}$@/fdlib/middleware/Daq/Daq.proto) contributes its own service. [Fdrpc.proto](@${fdBase}$@/fdlib/middleware/Fdrpc/Fdrpc.proto) defines the method option `Fdrpc.id` and the empty message type.

The [desktop build](@${fdBase}$@/ForgeTool/CMakeLists.txt) compiles shared `Fdrpc.pb.cc` and `Daq.npb.c` bindings. The device service definitions are read at runtime. After changing a shared schema, [refresh the bindings](../CodeGeneration.md#shared-middleware-bindings) and rebuild. For a service change, check the [firmware registry](../ForgeDriveMC/CodeGeneration.md#rpc-registry-and-test-fixtures) and reopen the dashboard with matching source files.

The importer owns descriptors. The dynamic message factory uses those descriptors to construct argument and return messages. Both must outlive the messages. A failed import leaves the inspector without a usable service catalog and displays file diagnostics. A successful import alone cannot prove that the connected firmware implements those IDs or message layouts.

### Device-provided schemas

Runtime loading allows a discovered device to supply its schema. The current implementation reads local files and has no device schema transfer or negotiation protocol. A future discovery path must identify the schema for the connected device, make the root and imports available to the loader, and establish compatibility before enabling calls. A device advertising a name alone cannot establish the method IDs or field definitions.

Keep the schema scoped to the device session. If it changes, stop outstanding work and rebuild the descriptors and messages together. Never retain a method pointer or a dynamic message across destruction of its importer. The [launchable lifecycle](Architecture.md#connection-and-launch-lifecycle) provides a natural boundary for reloading.

## Method lookup and selection

| Entry point | Behavior |
|---|---|
| `Search(name)` | Case-sensitive substring match against full method names, sorted by full name. The GUI offers matching entries alongside the service and RPC selectors. |
| `Search(name, true)` | Prefer the exact full name. Otherwise collect exact short names and service-qualified names. A caller must resolve ambiguity before invoking. |
| `Selected` and `Select` | Read or change the inspector selection. The method must belong to the loaded services. Selection alone sends no request. |
| `Prepare` | Construct separate direct-call messages for a method and parse protobuf JSON into the argument. Reject a busy tool or invalid arguments. |

For example, `Fdmc.Fdmc.GetPid` includes package, service and method. `Fdmc.GetPid` omits the package. `GetPid` works when unique. Search for `Pid` to find both `GetPid` and `SetPid`. The MCP adapter reports a missing match or up to four alternatives for an ambiguous name.

## Automatically populated GUI

[RenderRpcEx and RenderRpcRet](@${fdBase}$@/ForgeTool/FdrpcTool.cpp) use the selected method's input and output descriptors. The factory allocates messages for the two panes. The GUI walks their fields using protobuf reflection. A newly loaded method can therefore be inspected without writing a form for it.

| Schema field | Generated control |
|---|---|
| Integer or floating point | Numeric input for the declared C++ field type |
| Boolean or enum | Checkbox or selector with symbolic enum names |
| String | Text input with a 1024-byte editing buffer |
| Nested message | Expandable tree of fields |
| Repeated field or map | Indexed editors with add and remove controls. Maps expose entry keys and values. |
| Oneof | Choice of active member and editor for that member |

The return pane draws the same field hierarchy with editing disabled. It shows the inspector's return message, which can contain defaults before a reply arrives. When switching methods, if the previous output type matches the new input type, the inspector transfers that return message into the argument pane. Review the values before sending. A direct invocation uses separate messages and leaves the inspector's edits and selection intact.

### Follow GetPid

The [device schema](@${fdBase}$@/ForgeDriveMC/Fdmc/Fdmc.proto) declares `GetPid(GetPidArg) returns (Pid)` with method ID 13. The argument pane exposes `n` as a `PidType` selector. Choose `PidType_Speed` and send the request. The [firmware handler](@${fdBase}$@/ForgeDriveMC/PmsmControl/FdmcRpcDef.cpp) reads the selected controller's gains. The return pane displays `kp`, `ki`, `kd` and `type`. The matching [MCP example](Mcp.md#invoke-a-method) supplies the same argument by name.

## Device-specific RPC controls

A launchable with a known schema can provide a dedicated panel. For example, a speed controller panel could fix the controller type, label the gains and validate edits against the device's operating limits. The generic inspector remains useful for other methods. A schema describes the data shape. Device-specific controls supply the interpretation and validation.

For the current ForgeDriveMC path, resolve the method against the active tool and check its input and output types. A custom panel can use `RpcTool().Prepare(method, args)` with protobuf JSON and then `Send(true)` on its launchable. The latter calls `FdrpcTool::Call` and frames the payload. `Prepare` alone sends nothing. Check `RpcTool().OperationId()` after a successful send and follow completion through the operation record. The current direct-call path exposes no typed result callback for a custom panel.

A panel must never allocate its own request IDs, serialize a separate RPC envelope, write an RPC directly to the transport or consume replies independently. The same request and reply rules apply to every panel. The [MCP adapter](@${fdBase}$@/ForgeTool/FdrpcMcp.cpp) demonstrates the direct path.

## Request and reply lifecycle

1. **Prepare.** The GUI uses `callHdl`. A named call uses `direct`. Both share one `active` pointer. A second call on the same device fails while the first is pending. Other devices have independent tools.
2. **Encode.** `Call` obtains the method ID from `Fdrpc.id`, starts an operation record and allocates a 16-bit request ID. The [RPC prefix](../fdlib/middleware/Rpc.md#wire-format) contains the method and request IDs in little-endian order. The serialized argument follows. The [ABF limit](../fdlib/middleware/Abf.md#wire-format) leaves 250 bytes for the argument after the four-byte prefix.
3. **Send.** [LaunchFdmc::Send](@${fdBase}$@/ForgeTool/Fdmc/Fdmc.cpp) wraps the payload with `AbfId_Rpc` and submits one packet to the connection. A successful write means the transport accepted the packet. A framing or write failure cancels the call.
4. **Receive.** `Poll` feeds bytes into the ABF reader. `FrameHdl` passes RPC payloads to `Process`. A matching reply must carry both IDs. A dispatch error carries the original IDs and status. Unmatched replies leave the active call pending.
5. **Complete.** The tool decodes the return message, records the result and releases the active slot. Dispatch errors and nonzero enum fields named `err` produce a device failure. Invalid reply data produces a transport failure. Other application-specific status fields require interpretation by the caller.
6. **Recover.** `Update` checks a steady-clock deadline on each poll. The default RPC timeout is 100 ms from request preparation. The first poll at or after the deadline reports expiry, so the observed delay depends on the GUI loop. Closure or disconnection cancels the call. A timeout leaves the device outcome uncertain. Check device state before repeating a write.

The request ID travels on the wire. The application operation ID identifies the history record. An MCP JSON-RPC request ID identifies only the client exchange. These identifiers have different lifetimes.

## DAQ discovery

The [standalone DaqReceiver](@${fdBase}$@/ForgeTool/Fdmc/DaqReceiver.cpp) is compiled and [tested in isolation](@${fdBase}$@/fdlib/test/middleware/test_daq.cpp). It requests the registry, streams and channels one descriptor at a time, configures per-stream decoders and tracks the latest samples. Its independent discovery timeout is 3000 ms when polled. See the [DAQ contract](../fdlib/middleware/Daq.md#discovery-and-wire-format).

The current launchable routes only RPC frames. It has no live DAQ receiver or plot. The standalone receiver builds unframed discovery requests and matches replies using the high request-ID bit. Its assumption that interactive IDs stay in the lower half conflicts with `FdrpcTool::Call`, which increments a full 16-bit counter.

Before connecting this receiver to a device session, route descriptor and synchronization RPCs through FdrpcTool. Give the receiver the resulting metadata and route sample frames separately to its decoder. The integration needs a way to deliver completed discovery results to the receiver and coordinate its sequence with interactive calls. Verify changing values and loss recovery before claiming live acquisition.

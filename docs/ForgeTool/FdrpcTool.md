# FdrpcTool

[FdrpcSession](@${fdBase}$@/ForgeTool/FdrpcSession.h) handles method lookup, invocation and replies for one connection. FdrpcTool presents the inspector. DAQ discovery and MCP use the same session. See the [ownership decision](adr/RpcOwnership.md).

## Runtime schema loading

ForgeTool owns one registry. `SetPaths` sets ordered import roots and clears cached name resolutions. `Resolve` checks the name cache, then imports the first matching relative file. A malformed first match fails with diagnostics. `Load` imports an explicit path, including a new version at a previously used path. Imports search the root file’s directory first, then the configured roots.

The registry compares serialized descriptor graphs in root-first dependency order. Imported file names, dependency edges, definitions and method options including `Fdrpc.id` contribute to identity. Copies under different directories or root filenames share one handle. Parsing occurs outside the mutex. Concurrent resolutions of the same name share one import. Explicit imports deduplicate at registration. The registry retains each version until shutdown.

The registry accepts source schemas and generated `.desc` sets with dependencies first and the root last. `ResolveFingerprint` searches registered identities and throws on zero or multiple matches. To bootstrap independently, resolve [FdDev](../fdlib/middleware/FdDev.md) by name before attaching a session.

ForgeTool attaches only FdDev.desc for identification. The worker searches the configured roots in order for `<product>.desc`, then `<product>.proto`. It compares each candidate’s canonical CRC-32 with the advertised fingerprint. A mismatch allows the next candidate to match. Identical graphs share a handle. Distinct graphs with the same fingerprint cause an ambiguity error. If no candidate matches, the information popup reports the failure and offers manual schema loading.

[ForgeTool](@${fdBase}$@/ForgeTool/ForgeTool.cpp) includes the host Debug build’s `Fdmc.desc`, [Fdmc.proto](@${fdBase}$@/ForgeDriveMC/Fdmc/Fdmc.proto) and the application, Fdrpc, DAQ, FdDev and system protobuf import directories. The imported [Daq.proto](@${fdBase}$@/fdlib/middleware/Daq/Daq.proto) contributes its own service alongside [FdDev](../fdlib/middleware/FdDev.md). [Fdrpc.proto](@${fdBase}$@/fdlib/middleware/Fdrpc/Fdrpc.proto) defines the method option `Fdrpc.id` and the empty message type.

The [desktop build](@${fdBase}$@/ForgeTool/CMakeLists.txt) compiles shared `Fdrpc.pb.cc` and `Daq.npb.c` bindings. The device service definitions are read at runtime. After changing a shared schema, [refresh the bindings](../CodeGeneration.md#shared-middleware-bindings) and rebuild. For a service change, check the [firmware registry](../ForgeDriveMC/CodeGeneration.md#rpc-registry-and-test-fixtures) and restart ForgeTool with matching source files.

The importer owns descriptors. The dynamic message factory uses those descriptors to construct argument and return messages. Both must outlive the messages. A failed import leaves the inspector without a usable service catalog and displays file diagnostics. A successful import alone cannot prove that the connected firmware implements those IDs or message layouts.

### Device-provided schemas

The device supplies a fingerprint. The desktop loads local descriptors and uses the attached application contract for service discovery. A standalone middleware descriptor only describes a possible service.

Keep a schema handle alongside borrowed method pointers and dynamic messages. A session retains its schema through completion. Attaching a replacement requires an idle session and clears prepared messages and inspector state.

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

For the current ForgeDriveMC path, resolve the method against the active tool and check its input and output types. A custom panel can use `RpcTool().Prepare(method, args)` with protobuf JSON and then `Send(true)` on its launchable. The latter calls `FdrpcSession::Call` and frames the payload. `Prepare` alone sends nothing. Check `RpcTool().OperationId()` after a successful send and follow completion through the operation record. The current direct-call path exposes no typed result callback for a custom panel.

A panel must never allocate its own request IDs, serialize a separate RPC envelope, write an RPC directly to the transport or consume replies independently. The same request and reply rules apply to every panel. The [MCP adapter](@${fdBase}$@/ForgeTool/FdrpcMcp.cpp) demonstrates the direct path.

## Request and reply lifecycle

1. **Prepare.** The GUI uses `callHdl`. A named call uses `direct`. Both share one `active` pointer. A second call on the same device fails while the first is pending. Other devices have independent tools.
2. **Encode.** `Call` obtains the method ID from `Fdrpc.id`, starts an operation record and allocates a 16-bit request ID. The [RPC prefix](../fdlib/middleware/Rpc.md#wire-format) contains the method and request IDs in little-endian order. The serialized argument follows. The [ABF limit](../fdlib/middleware/Abf.md#wire-format) leaves 250 bytes for the argument after the four-byte prefix.
3. **Send.** [FdrpcConnection::Send](@${fdBase}$@/ForgeTool/FdrpcConnection.cpp) wraps the payload with `AbfId_Rpc` and submits one packet to the connection. A successful write means the transport accepted the packet. A framing or write failure cancels the call.
4. **Receive.** `Poll` feeds bytes into the ABF reader. `FrameHdl` passes RPC payloads to `Process`. A matching reply must carry both IDs. A dispatch error carries the original IDs and status. Unmatched replies leave the active call pending.
5. **Complete.** The tool decodes the return message, records the result and releases the active slot. Dispatch errors and nonzero enum fields named `err` produce a device failure. Invalid reply data produces a transport failure. Other application-specific status fields require interpretation by the caller.
6. **Recover.** `Update` checks a steady-clock deadline on each poll. The default RPC timeout is 100 ms from request preparation. The first poll at or after the deadline reports expiry, so the observed delay depends on the GUI loop. Closure or disconnection cancels the call. A timeout leaves the device outcome uncertain. Check device state before repeating a write.

The request ID travels on the wire. The application operation ID identifies the history record. An MCP JSON-RPC request ID identifies only the client exchange. These identifiers have different lifetimes.

## DAQ discovery

[LaunchFdmc](@${fdBase}$@/ForgeTool/Fdmc/Fdmc.cpp) uses the direct RPC slot for GetRegistry, GetStream, GetChannel and StreamSync. The completion callback receives the parsed response during Finish. The descriptor adapter serializes it for the existing nanopb validation in DaqReceiver. Discovery walks the stream count and each channel count in order. The schema defines no page token. The isolated receiver's request encoder is used only by its standalone tests. See [DaqTool](DaqTool.md).

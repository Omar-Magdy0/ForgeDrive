# MCP integration

The Model Context Protocol (MCP) exposes the running desktop's connections, launchables, RPC tools and operation records. A client can use a connection opened in the GUI. A selection made through MCP appears in the same inspector. The [integration decision](adr/McpIntegration.md) explains the shared execution model.

## Enable local access

Set `FORGETOOL_MCP_TOKEN` to a random secret of at least 32 characters before starting ForgeTool. Leave it unset to disable the endpoint. Start the desktop or run `ForgeTool --headless` for the same service without a display. The [Python client](@${fdBase}$@/ForgeTool/python/README.md) attaches to an existing server. A client with the token can open connections and issue device commands, including motor configuration changes.

| Setting | Client requirement |
|---|---|
| Endpoint | Streamable HTTP POST to `http://127.0.0.1:8765/mcp`. Use the literal host and port. |
| Authorization | `Authorization: Bearer <token>`. The server rejects requests carrying an `Origin` header. |
| Media types | `Content-Type: application/json` and `Accept: application/json, text/event-stream` |
| Protocol | Initialize with MCP `2025-06-18`. If sending `MCP-Protocol-Version`, use that version. |
| Limits | 8 KiB request headers, 16 KiB request body and 16 KiB serialized tool text |

[The transport](@${fdBase}$@/ForgeTool/Mcp.cpp) uses JSON responses. GET returns 405. Send `initialize` with protocol version, client information and capabilities, then `notifications/initialized`. Notifications receive HTTP 202. Use `tools/list` to inspect the registered schemas and `tools/call` to dispatch an action. The server also accepts `ping`.

## Tool reference

Every tool takes an `action`. The table gives the remaining arguments. The slash in `comm/tcp/connect` separates the tool name from the interface and operation. Send `name: "comm"` and `action: "tcp/connect"` in one `tools/call` request. Use the connection ID returned by `comm` for launch and RPC actions. Use numeric operation IDs for history and diagnostics.

| Tool | Actions and arguments | Result |
|---|---|---|
| [comm](@${fdBase}$@/ForgeTool/CommMcp.cpp) | `list` active connections, `usb/discover`, `usb/connect` or `usb/disconnect` with `id`, `tcp/connect` with `address` and `port`, `tcp/disconnect` with `id` | Endpoint IDs, USB product names or connection status |
| [launch](@${fdBase}$@/ForgeTool/LaunchablesMcp.cpp) | `list`, `start` or `stop` by connection `id` | Active IDs or window status. Current starts open ForgeDriveMC. |
| [daq](DaqTool.md#automation) | Supply the connection ID. Inspect signals, configure plot and recording selection, start or stop recording, retrieve recent samples, export a capture and save or load a stream layout. | Acquisition state, paged metadata, bounded samples or file path |
| [rpc](@${fdBase}$@/ForgeTool/FdrpcMcp.cpp) | Supply `id` and `name`. Use `search` for a substring, `describe` for fields, `select` for GUI selection or `invoke` with an `args` object. Use `load` with a schema path or `rmw` with a setter name, getter args and changes. | Full names, argument metadata, selection or pending operation ID |
| [state](@${fdBase}$@/ForgeTool/LaunchablesMcp.cpp) | `summary`, `gui` or `comm` | Application overview, GUI context or communication state |
| [history](@${fdBase}$@/ForgeTool/ToolRegistration.cpp) | `list` with optional `component`, `after`, `limit`. Use `get` with operation `id` and optional `diagnostics: true`. | Recent rows or one operation with its available arguments and result |
| [logs](@${fdBase}$@/ForgeTool/ToolRegistration.cpp) | `list` with optional `component`, `severity` (`INFO` or `ERR`), operation `id`, `after`, `limit` | Diagnostic rows with their own IDs and associated operation IDs |

The paged actions `comm list`, `comm usb/discover`, `launch list` `rpc search` and `daq signals` take `offset` and `limit`. The default page size is 12. Use the returned `next` as the next offset. The maximum page size is 32. History and logs use record IDs for incremental retrieval.

A successful tool call returns JSON encoded as text in `result.content[0].text`. Parse that text to read the result. A handler failure sets `isError` and supplies an explanation. Invalid JSON-RPC requests use the protocol error object. A device failure after successful submission appears in the operation record.

The `rpc rmw` action returns a parent operation ID. ForgeTool preserves the submitted getter arguments and maps the reply into the setter before applying the requested fields. A failed getter or identity check prevents the setter. This sequence is not atomic on the device.

## Choose a communication interface

Use `comm` with `{"action":"list"}` for active connections across interfaces. The result contains sorted IDs and an optional next offset. Discovery is interface-specific. The [communication adapter](@${fdBase}$@/ForgeTool/CommMcp.cpp) publishes the available actions in its input schema.

| Operation | Example arguments |
|---|---|
| Discover USB devices | `{"action":"usb/discover"}` |
| Connect a discovered USB device | `{"action":"usb/connect","id":"usb:1:4"}` |
| Disconnect USB | `{"action":"usb/disconnect","id":"usb:1:4"}` |
| Connect TCP | `{"action":"tcp/connect","address":"192.168.1.50","port":5001}` |
| Disconnect TCP | `{"action":"tcp/disconnect","id":"tcp:192.168.1.50:5001"}` |

Use the actual discovered USB ID or the ID returned by TCP connect. USB connect refreshes discovery before matching the ID. TCP uses the supplied address and port directly. The address can be an IP address or a resolvable name of up to 63 bytes. The port must be an integer from 1 to 65535. Loopback applies to the MCP listener. The TCP device may be on another machine.

Clients using the earlier `scan`, `connect` or `disconnect` actions must select the interface explicitly. For TCP, rename `host` to `address`. A mismatched ID prefix or an unexpected field produces a tool error before issuing a connection operation.

## Invoke a method

For a known TCP endpoint, use these `tools/call` parameters in order. Replace the example endpoint with the intended device and use the actual returned IDs.

| Tool | Arguments |
|---|---|
| `comm` | `{"action":"tcp/connect","address":"127.0.0.1","port":5001}` |
| `launch` | `{"action":"start","id":"tcp:127.0.0.1:5001"}` |
| `rpc` | `{"action":"invoke","id":"tcp:127.0.0.1:5001","name":"Fdmc.GetPid","args":{"n":"PidType_Speed"}}` |
| `history` | `{"action":"get","id":3,"diagnostics":true}` |

The example assumes operation 3. The actual invocation returns a value such as `{"operation":3,"status":"pending"}`. Query that ID until the status is terminal. If the connection and dashboard already exist, start with the invocation. For an unfamiliar schema, search for `Pid` and describe the chosen method. A method with no arguments still requires `"args":{}`.

`rpc select` changes the GUI selection. `rpc invoke` resolves the supplied name independently and preserves the selection. Both use the [device's FdrpcTool](FdrpcTool.md) even when its dashboard is closed. Check the per-device resolution in state summary before invoking application methods. The server rejects a conflicting invocation while the device is busy.

## State, history and diagnostics

Use `state` with one of the following actions. Each view reads the running application without starting a scan or sending a device request.

| Action | Context returned |
|---|---|
| `summary` | Main page, focused window when known, connection count and per-device RPC selection, busy state, identification, product, fingerprint and resolution |
| `gui` | Main page, active USB or TCP tab on Connections, current status text when present, focused window when known and open launchables with their resource IDs, titles and visibility |
| `comm` | Supported interfaces, active connection IDs and the number of USB devices in the last discovery result |

For example, `{"action":"gui"}` can return `{"page":"Connections","tab":"USB","focused":"ForgeDriveMC:tcp:127.0.0.1:5001","windows":[{"id":"tcp:127.0.0.1:5001","title":"ForgeDriveMC:tcp:127.0.0.1:5001","visible":true}]}`. The main page and the focused dashboard can differ. Focus and visibility describe the last rendered frame. A minimized dashboard may remain open and continue polling. The `focused` field is absent when no ForgeTool window has focus. Titles omit internal ImGui identifiers.

[Operations](@${fdBase}$@/ForgeTool/Operations.h) records actions from the application, including GUI and MCP calls. A record starts as `pending` and finishes with a status such as `ok`, `device`, `transport`, `invalid` or `timeout`. A completed operation also produces a diagnostic entry.

History and diagnostics each retain up to 256 entries in memory. They have independent increasing IDs. A list defaults to the latest ten matching rows. Supply `after` to read the earliest matching rows strictly after the cursor. Advance the cursor using the last ID from the same list. A pending operation may complete under its existing ID, so use `history get` to check it again.

For an RPC, `history get` returns the method name in `id` and the numeric record ID in `operation`. The `args` and successful `detail` fields contain protobuf JSON strings. Error details can be plain text. Details are capped at 4096 bytes. The current record identifies the method and operation, so retain the originating connection ID in the client when using multiple devices.

## Dispatch and registration

[ForgeTool::Register](@${fdBase}$@/ForgeTool/ToolRegistration.cpp) composes the component adapters before startup. The HTTP worker validates requests and dispatches by registered name. A tool call hands one task to `Mcp::Poll` on the GUI thread. The HTTP worker waits up to five seconds for the handler. A task still waiting for the GUI is withdrawn. A task already running may finish after the client receives an error. Inspect history before retrying.

The five-second handoff timeout covers the handler. The [device reply deadline](FdrpcTool.md#request-and-reply-lifecycle) defaults to 100 ms and is tracked separately by FdrpcTool. Return a pending ID promptly for device calls so the GUI loop can continue polling.

To expose a new component, follow the [communication adapter](@${fdBase}$@/ForgeTool/CommMcp.cpp).

1. Define an input structure in the adapter. Register its handler with `Mcp::Register<Input>` and add the component's registration call to the application entry point.
2. [Glaze schema generation](@${fdBase}$@/ForgeTool/McpSchema.h) supplies property types. The compact schema requires `action` and disallows additional properties. Document action-specific arguments in the description and enforce them in the handler with [argument helpers](@${fdBase}$@/ForgeTool/McpArguments.cpp).
3. Resolve the live component on each call. Use the same validation, operations and lifecycle as the GUI. Keep protocol types at the adapter boundary. For a device RPC, use the existing FdrpcTool.
4. Return only the information needed for the next action. Check duplicate registration, invalid inputs, result bounds and GUI visibility using the [verification workflow](Verification.md).

The transport remains independent of device families. A new firmware method becomes visible through the existing `rpc` tool when the dashboard loads the updated schema.

---
name: forgetool-mcp
description: Operate and validate ForgeTool in ForgeDrive. Use for launching the desktop and its MCP server, connecting TCP or USB devices, running ForgeDriveMC host simulation, opening dashboards, inspecting RPCs and setpoints, reading command history or diagnostics, and testing ForgeTool integrations.
---

# ForgeTool sessions

Work from the ForgeDrive root. Follow AGENTS.md. Use the [desktop guide](../../../docs/ForgeTool/index.md) and [MCP contract](../../../docs/ForgeTool/Mcp.md) for current behavior. For a new session or integration check, see [host simulation and verification](references/integration.md). For direct HTTP access, see the [Python examples](references/client.md).

## Start or reuse ForgeTool

- Reuse the running GUI and its authenticated MCP connection. The GUI owns the server, device connections, launchables and operation records. Closing it loses history. If credentials are unavailable, ask for access or permission to restart.
- For a fresh launch, check the graphical session and executable. Build only when needed. In a private shell shared with the client, run:

```sh
export FORGETOOL_MCP_TOKEN="$(python3 -c 'import secrets; print(secrets.token_hex(32))')"
./ForgeTool/build/debug/ForgeTool &
```

- Keep the GUI alive and the token private. Use a random secret of at least 32 characters. Keep it out of output, command arguments and repository files. Across separate tool calls, retain the process handle and use private environment sharing.
- Prefer an available ForgeTool MCP client. Otherwise use the local HTTP example. Verify initialization, tool discovery and ping. Expect `comm`, `launch`, `rpc`, `state`, `logs` and `history`. For an MCP-only request, stop here.
- USB permission errors can coexist with working MCP and TCP. Check the GUI startup output for `MCP unavailable` if the endpoint fails. Check the listener, token, literal host and protocol version before restarting.

## Attach a device

Use the requested target. For a host simulation, verify the listener as described in the [integration guide](references/integration.md). Ask which target to use if several fit. In the examples, `tool(service, action, **fields)` calls the named MCP tool with `action` and the remaining fields as arguments.

1. Inspect `tool("comm", "list")` and `tool("launch", "list")`. Follow any `next` offset until the target is found or the list ends. Reuse matching resources.
2. For a new TCP connection, call `tool("comm", "tcp/connect", address="127.0.0.1", port=5001)` with the intended endpoint. For USB, use `tool("comm", "usb/discover")` and pass the discovered ID to `tool("comm", "usb/connect", id=device)`. Confirm `connected` and retain the returned string ID.
3. If requested, open the dashboard with `tool("launch", "start", id=device)`. Verify `running`, the ID in the launch list and the window in `tool("state", "gui")`. A minimized window can still poll. A successful RPC establishes a device reply.
4. Leave the session open unless asked to close it. To release a session, stop the launchable with `launch` action `stop`, then use the matching `comm` action `tcp/disconnect` or `usb/disconnect` with the same ID.

## Inspect and invoke RPCs

- Search with a nonempty, case-sensitive substring. Use the exact full method name returned by the live dashboard. Inspect `describe` for argument names, types and returns. An empty request still requires `args={}`.
- Use `select` only to change the GUI selection. Direct invocation works independently of the selected method. A selected setter gives no authorization to write. Obtain explicit owner approval before flashing or actuating hardware.
- For the active mechanical setpoint, search `Setpoint` and choose the getter. The host session exposed `Fdmc.Fdmc.GetSetpoint`. Report `val` with `mechMode`. Check the [schema](../../../ForgeDriveMC/Fdmc/Fdmc.proto) and [getter](../../../ForgeDriveMC/PmsmControl/PmsmControlApi.cpp) before assigning units. Clarify an ambiguous request for electrical current.
- Treat an invocation as submitted until its numeric `operation` reaches a terminal status. Poll `tool("history", "get", id=operation, diagnostics=True)` with a bounded wait. Decode the JSON string in `detail` on success. For failures, report status and diagnostics. A GUI command can finish after an HTTP timeout. Inspect history before retrying and never automatically replay a state change.

## Read operation history

[Operations.h](../../../ForgeTool/Operations.h) retains up to 256 operations and 256 diagnostics in separate in-memory queues. GUI and MCP actions share them. List calls default to the latest ten. For the full retained history use the [pagination example](references/client.md#all-retained-operations). Include timestamps, IDs, actions, targets and statuses. Fetch individual results with `history get` by operation number. For diagnostics use `tool("logs", "list", id=operation)`. Log cursors use diagnostic IDs. Refresh pending operations by ID because their status can change without a new row.

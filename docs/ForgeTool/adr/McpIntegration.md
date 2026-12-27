# Expose shared application operations through MCP

**Status** Accepted

**Scope** Local automation of the running ForgeTool desktop, component registration and dispatch.

## Context and constraints

An automation client needs to inspect and operate the same device as the person using the dashboard. The GUI owns launchable lifetime and mutable RPC state. A client may issue commands that change device settings. Tool definitions also consume client context, especially when a device exposes many methods.

## Alternatives considered

A separate process with its own connections would create competing owners and duplicate state. A custom socket protocol would require client-specific integration. Registering each firmware method as a tool would make the catalog vary by device and repeat schema information.

## Decision and rationale

Use opt-in MCP Streamable HTTP on loopback with a bearer token and host and origin checks. Keep HTTP, JSON-RPC and tool dispatch in the transport. Register compact action-based tools in component adapters. Discover service methods on demand through the device's FdrpcTool.

Use explicit interface paths in the communication action, such as `usb/discover` and `tcp/connect`. This keeps transport selection independent of argument shape. Keep the active connection list common to all interfaces. Separate the application summary, GUI context and communication state so a client can inspect a single view without triggering discovery.

Run handlers on the GUI thread against live application objects. Return an operation ID for an outstanding device call. Clients can retrieve status and diagnostics when needed. This preserves the same ownership and validation paths as the dashboard.

## Consequences and reconsideration

The endpoint depends on a running graphical session. A slow handler can delay GUI work. A client timeout after dispatch leaves the outcome uncertain. Inspect history before retrying a state-changing request. The token authorizes all registered tools and history is bounded and local to the process.

Revisit the access model before supporting remote clients or separate permission levels. Revisit dispatch if measured GUI delays justify a different execution model. Preserve one owner for each device session.

## Evidence and related records

- [MCP interface](../Mcp.md), [transport](@${fdBase}$@/ForgeTool/Mcp.cpp) and [registration](@${fdBase}$@/ForgeTool/ToolRegistration.cpp)
- [Loopback check](@${fdBase}$@/ForgeTool/test/check_mcp.py) and [verification workflow](../Verification.md)
- [Device launchables](DeviceLaunchables.md) and [RPC ownership](RpcOwnership.md)

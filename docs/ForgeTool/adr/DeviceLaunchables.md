# Give each active device one launchable

**Status** Accepted

**Scope** ForgeTool connection attachment, dashboard selection, stream ownership and window lifetime.

## Context and constraints

Devices can share USB or TCP while exposing different controls and data. A motor controller and a measurement instrument may need unrelated layouts. A stream can carry replies and samples in consecutive frames. Independent readers could split a frame or consume each other's data.

## Alternatives considered

A single dashboard with device-specific branches would concentrate unrelated presentation and state in the shell. Opening a separate reader for each tool would simplify individual panels but make frame ownership ambiguous. A per-device workspace lets panels share one reader and a common session lifetime.

## Decision and rationale

ForgeTool owns a session for each active connection and at most one launchable for that session. The receiver routes frames to the RPC queue and optional DAQ callbacks. The dashboard owns its controls and plots and borrows the shared session and inspector.

Open a dashboard only on an explicit launch request from the connection page or MCP. Keep the connection page responsible for transport access. Let the device family determine the dashboard. Different launchables can use different layouts, widgets and protocols. A second start for the same connection reuses the active instance.

## Consequences and reconsideration

Closing a dashboard releases its tools. Disconnecting invalidates the session and closes the dashboard. Reconnecting creates fresh session state. A launchable must guard borrowed transport access during teardown.

The current implementation starts only `LaunchFdmc`. A second family requires a reliable device identity and a selection path shared by GUI and MCP. Revisit the connection-to-device mapping if one physical endpoint serves several independently addressed devices.

## Evidence and related records

- [Program architecture](../Architecture.md) and [launch lifecycle](@${fdBase}$@/ForgeTool/Comm.cpp)
- [Window and polling loop](@${fdBase}$@/ForgeTool/ForgeTool.cpp)
- [RPC ownership](RpcOwnership.md) and [ABF framing](../../fdlib/middleware/adr/Abf.md)

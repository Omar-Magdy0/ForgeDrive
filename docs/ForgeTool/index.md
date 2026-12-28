# ForgeTool

[ForgeTool](@${fdBase}$@/ForgeTool/ForgeTool.cpp) is the desktop application for connecting to devices, inspecting their services and operating device-specific tools. A **launchable** is the workspace for one connected device. It owns that device's dashboard and tools. Every RPC for the device goes through its **FdrpcTool** instance, including calls from custom controls and the Model Context Protocol (MCP) interface.

| Guide | What to look up |
|---|---|
| [Program architecture](Architecture.md) | Connection ownership, device selection, launchable lifetime, GUI rendering and thread boundaries |
| [FdrpcTool](FdrpcTool.md) | Runtime schema loading, automatic argument and return views, custom controls, request tracking and DAQ discovery |
| [DaqTool](DaqTool.md) | Live signals, recording, capture and loss diagnostics |
| [MCP integration](Mcp.md) | Local access, tool arguments, shared state, operation history and component registration |
| [Verification](Verification.md) | Desktop build, lookup and registration checks, simulated peer and device-session checks |

## Start a session

Build the [desktop target](../Build.md) with `python3 tools/fd.py ForgeTool build`. Run `ForgeTool/build/debug/ForgeTool` in a graphical session with the source schemas available.

1. Open **Connections**. Scan for USB devices or enter a TCP address and port. Connect to the intended endpoint.
2. Use the launch button on its connection card. The current launcher opens a ForgeDriveMC dashboard. Starting it again reuses the active window.
3. Search for a method or select a service and method. Check the argument fields, send the request and inspect the return pane. [Follow GetPid](FdrpcTool.md#follow-getpid) for a worked example.
4. Close the dashboard to stop its tools. Disconnect separately to release the transport.

The desktop currently imports local schemas when the dashboard starts. Device-provided schemas and automatic selection of different dashboards are [extension points](Architecture.md#device-specific-dashboards). Use the device window’s **View** menu to show or hide DAQ controls, RPC controls and individual stream plots. The default workspace stacks the controls on the left and places the first two plots side by side on the right. Drag the divider to resize the regions. Use **Layout** to split or group panels within a region, then drag tabs within a group to reorder them. Dear ImGui saves the docking layout per connection. Closing a panel leaves the device session running.

## Related decisions

| Decision | Scope |
|---|---|
| [One launchable per connected device](adr/DeviceLaunchables.md) | Device-specific dashboards and exclusive stream ownership |
| [One RPC owner per device](adr/RpcOwnership.md) | Dynamic descriptors, generic and custom controls, request correlation |
| [MCP adapters share application operations](adr/McpIntegration.md) | Loopback access, registration and GUI-thread dispatch |

The desktop uses the shared [RPC contract](../fdlib/middleware/Rpc.md), [ABF framing](../fdlib/middleware/adr/Abf.md), [independent packing and framing](../fdlib/middleware/adr/Framing.md) and [portable decoder](../fdlib/middleware/adr/Decoder.md). See the [repository architecture](../Architecture.md) for the dependency direction.

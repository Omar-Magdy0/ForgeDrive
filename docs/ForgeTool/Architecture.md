# ForgeTool program architecture

The desktop shell manages connections and windows. A launchable owns the tools for one connected device. Different devices can have entirely different dashboards, even when they use the same transport. The [launchable decision](adr/DeviceLaunchables.md) defines this boundary.

## Ownership and entry points

| Owner | Responsibility | Entry points |
|---|---|---|
| [ForgeTool](@${fdBase}$@/ForgeTool/ForgeTool.h) | Application lifetime, main window, active launchables and operation records | `Start`, `Stop`, `Launch<T>`, `FindTool` |
| [ConnectionPage](@${fdBase}$@/ForgeTool/Comm.cpp) | Discovery, connection setup and resource IDs | `Scan`, `Connect`, `Connections`, `Disconnect` |
| [Host transports](@${fdBase}$@/fdlib/host/comm/IComm.h) | Byte transfer and disconnect notification | `IComm::Read`, `Write`, `DisconnectFlag` |
| [Launchable](@${fdBase}$@/ForgeTool/ForgeTool.h) | Window identity, polling, rendering and closure | `Poll`, `Render`, `RenderImpl`, `Close` |
| [LaunchFdmc](@${fdBase}$@/ForgeTool/Fdmc/Fdmc.h) | ForgeDriveMC dashboard and DAQ subscription | `Poll`, `RenderImpl`, `Send` |
| [FdrpcTool](FdrpcTool.md) | Inspector for a session with shared descriptors and private request state | `Search`, `Prepare`, `Call`, `Process`, `Update` |
| [MCP integration](Mcp.md) | Local access to the same operations and state | `Register`, `Mcp::Poll` |

## Connection and launch lifecycle

The [connection page](@${fdBase}$@/ForgeTool/ConnectionPage.cpp) and [MCP adapter](@${fdBase}$@/ForgeTool/CommMcp.cpp) use the same transports. Each frame, ForgeTool reconciles active endpoints with its device sessions.

- **USB** uses `usb:<bus>:<address>`. [Usbxch](@${fdBase}$@/fdlib/host/comm/Usbxch.cpp) owns the device and transfer lifetime. `Snapshot` copies connection metadata under the registry lock. The session uses `WithConnection` for attachment and each read or write. A snapshot pointer alone gives no lifetime guarantee.
- **TCP** uses `tcp:<address>:<port>`. [TcpClient](@${fdBase}$@/fdlib/host/comm/TcpClient.h) keeps shared clients in its registry. Connecting to the same address and port reuses the client. Writes queue on the I/O thread. The session receiver thread polls nonblocking reads and can detect EOF.

These IDs identify endpoints for the current session. A USB address can change on reconnection. Resolve the current connection before starting a tool. A session borrows its connection and retains a shared disconnect flag.

[PollDevices](@${fdBase}$@/ForgeTool/Comm.cpp) starts one receiver per endpoint. Each connection owns ABF state, the RPC client, bootstrap descriptors and the device information reply. The GUI thread drains replies and checks deadlines even when every window is closed. The registry shares immutable schemas across devices.

On disconnect, the session cancels outstanding calls and the application closes its dashboard. A reconnect starts fresh request state. Closing only the dashboard detaches DAQ callbacks and cancels pending DAQ discovery. The connection and inspector remain available.

## Device-specific dashboards

A connected device gets one launchable when its tools start. That launchable may present several panels. For example, a motor controller could show gains, setpoints and faults, while an acquisition device could show channels, trigger settings and plots. These are design examples. The current [ForgeDriveMC implementation](@${fdBase}$@/ForgeTool/Fdmc/Fdmc.cpp) shows the generic RPC inspector.

When adding a device family, apply these boundaries.

1. Attach the standalone FdDev schema and send GetDeviceInfo using RPC 8032. Keep the reply with the session.
2. Resolve the advertised product and fingerprint against local schemas on the application worker. Attach the unique match when the RPC client is idle. A timeout, device error, missing schema, fingerprint mismatch or collision leaves the connection available for manual selection.
3. Select a dashboard using product and contract. Product `Fdmc` selects ForgeDriveMC, which requires GetPid and the four DAQ methods with their expected IDs and request and response types. A compatible revision can use the same dashboard. Unknown products retain generic RPC access through MCP.
4. Pass the existing session and inspector to the dashboard. Open the dashboard explicitly using the connection card or MCP launch start. A second start reuses the open window.

## GUI and execution order

[main](@${fdBase}$@/ForgeTool/ForgeTool.cpp) initializes USB and TCP, runs the application and deinitializes both transports after the application exits. The constructor creates the GLFW window, OpenGL context, ImGui and ImPlot contexts. [ForgeStyle](@${fdBase}$@/ForgeTool/Style.h) supplies geometry, colors, fonts and plot styling.

Each iteration of the GUI loop follows this order.

1. Poll device sessions, then open launchables. The receiver owns the incremental ABF reader. LaunchFdmc advances DAQ discovery and recording transitions.
2. Run a pending MCP handler on the GUI thread. Copy pending shell state to the current frame under `stateMutex`.
3. Poll GLFW events and begin the ImGui frame. Draw the main menus, navigation, selected page and status area. The Connections page is active. The Launchables page currently has an empty renderer.
4. Remove closed launchables and call `Launchable::Render` for the rest. The window wrapper calls `RenderImpl` only when ImGui returns a drawable window. Polling continues when the window is minimized.
5. Render the main framebuffer and additional viewports, then swap buffers.

The ForgeDriveMC dashboard places request and return panes side by side when two 300-pixel panes plus spacing fit. Otherwise it stacks them. The resource ID identifies the connection. The window name also includes an internal ImGui identity suffix. The shell and launchables record focus and visibility while rendering. [MCP state](Mcp.md#state-history-and-diagnostics) exposes the last rendered context with stable titles.

The GUI thread owns the launchable collection and RPC state. See [DaqTool](DaqTool.md) for acquisition and plot worker ownership. `Exec` queues background work on a separate worker. `SetStatus` publishes pending status under the state lock. That lock protects shell state only. Keep ImGui calls, launchable mutation and RPC operations on the GUI thread. The [MCP handoff](Mcp.md#dispatch-and-registration) follows this rule.

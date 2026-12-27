# ForgeTool program architecture

The desktop shell manages connections and windows. A launchable owns the tools for one connected device. Different devices can have entirely different dashboards, even when they use the same transport. The [launchable decision](adr/DeviceLaunchables.md) defines this boundary.

## Ownership and entry points

| Owner | Responsibility | Entry points |
|---|---|---|
| [ForgeTool](@${fdBase}$@/ForgeTool/ForgeTool.h) | Application lifetime, main window, active launchables and operation records | `Start`, `Stop`, `Launch<T>`, `FindTool` |
| [ConnectionPage](@${fdBase}$@/ForgeTool/Comm.cpp) | Discovery, connection setup and resource IDs | `Scan`, `Connect`, `Connections`, `Disconnect` |
| [Host transports](@${fdBase}$@/fdlib/host/comm/IComm.h) | Byte transfer and disconnect notification | `IComm::Read`, `Write`, `DisconnectFlag` |
| [Launchable](@${fdBase}$@/ForgeTool/ForgeTool.h) | Window identity, polling, rendering and closure | `Poll`, `Render`, `RenderImpl`, `Close` |
| [LaunchFdmc](@${fdBase}$@/ForgeTool/Fdmc/Fdmc.h) | ForgeDriveMC dashboard, connection attachment, framing and service routing | `Attach`, `Poll`, `FrameHdl`, `Send` |
| [FdrpcTool](FdrpcTool.md) | Per-device descriptors, argument and return messages, request and reply state | `Search`, `Prepare`, `Call`, `Process`, `Update` |
| [MCP integration](Mcp.md) | Local access to the same operations and state | `Register`, `Mcp::Poll` |

## Connection and launch lifecycle

The [connection page](@${fdBase}$@/ForgeTool/ConnectionPage.cpp) presents USB discovery and TCP setup above the active connections. The [MCP communication adapter](@${fdBase}$@/ForgeTool/CommMcp.cpp) calls the same operations. A successful connection makes a transport available. Starting a dashboard is a separate action.

- **USB** uses `usb:<bus>:<address>`. [Usbxch](@${fdBase}$@/fdlib/host/comm/Usbxch.cpp) owns the device and transfer lifetime. `Snapshot` copies connection metadata under the registry lock. The launchable uses `WithConnection` for attachment and each read or write. A snapshot pointer alone gives no lifetime guarantee.
- **TCP** uses `tcp:<address>:<port>`. [TcpClient](@${fdBase}$@/fdlib/host/comm/TcpClient.h) keeps shared clients in its registry. Connecting to the same address and port reuses the client. Writes queue on the I/O thread. The launchable receiver thread polls nonblocking reads and can detect EOF.

These IDs identify endpoints for the current session. A USB address can change on reconnection. Resolve the current connection before starting a tool. A launchable borrows its connection and retains a shared disconnect flag.

[ForgeTool::Start](@${fdBase}$@/ForgeTool/Comm.cpp) finds an open `LaunchFdmc` for the connection or constructs and attaches one. The application owns it through a `unique_ptr`. A failed attachment marks the window for closure. `Stop` requests closure and the frame loop removes the object. Closing the window leaves the connection available for another launch.

A disconnect ends the session. The launchable checks the flag before and after reading and cancels an outstanding call on loss. The destructor also cancels a pending call when the window closes. A new session starts with fresh descriptors and request state.

## Device-specific dashboards

A connected device gets one launchable when its tools start. That launchable may present several panels. For example, a motor controller could show gains, setpoints and faults, while an acquisition device could show channels, trigger settings and plots. These are design examples. The current [ForgeDriveMC implementation](@${fdBase}$@/ForgeTool/Fdmc/Fdmc.cpp) shows the generic RPC inspector.

When adding a device family, apply these boundaries.

1. Identify the device and select its launchable and schema source at startup. The current `Start` and `FindTool` paths explicitly use `LaunchFdmc`. USB enumeration and TCP connection establish transport access. They currently supply no dashboard selection or schema exchange.
2. Keep the device's controls, display state and protocol routing inside its launchable. Give the connection one stream reader. Multiple windows reading the same byte stream could consume each other's replies.
3. Create one [FdrpcTool](FdrpcTool.md) for that device. Route generic inspection, custom controls and background RPC requests through it. Keep device-specific validation and presentation close to the controls.
4. Advance communication in `Poll` and draw the dashboard in `RenderImpl`. Release session state on close or disconnect. Extend the shared launch and lookup paths so GUI and MCP resolve the same instance.

## GUI and execution order

[main](@${fdBase}$@/ForgeTool/ForgeTool.cpp) initializes USB and TCP, runs the application and deinitializes both transports after the application exits. The constructor creates the GLFW window, OpenGL context, ImGui and ImPlot contexts. [ForgeStyle](@${fdBase}$@/ForgeTool/Style.h) supplies geometry, colors, fonts and plot styling.

Each iteration of the GUI loop follows this order.

1. Poll open launchables. `LaunchFdmc::Poll` checks disconnection, drains the bounded RPC reply queue, advances RPC timeouts and services DAQ discovery and recording transitions. The receiver owns the incremental ABF reader.
2. Run a pending MCP handler on the GUI thread. Copy pending shell state to the current frame under `stateMutex`.
3. Poll GLFW events and begin the ImGui frame. Draw the main menus, navigation, selected page and status area. The Connections page is active. The Launchables page currently has an empty renderer.
4. Remove closed launchables and call `Launchable::Render` for the rest. The window wrapper calls `RenderImpl` only when ImGui returns a drawable window. Polling continues when the window is minimized.
5. Render the main framebuffer and additional viewports, then swap buffers.

The ForgeDriveMC dashboard places request and return panes side by side when two 300-pixel panes plus spacing fit. Otherwise it stacks them. The resource ID identifies the connection. The window name also includes an internal ImGui identity suffix. The shell and launchables record focus and visibility while rendering. [MCP state](Mcp.md#state-history-and-diagnostics) exposes the last rendered context with stable titles.

The GUI thread owns the launchable collection and RPC state. See [DaqTool](DaqTool.md) for acquisition and plot worker ownership. `Exec` queues background work on a separate worker. `SetStatus` publishes pending status under the state lock. That lock protects shell state only. Keep ImGui calls, launchable mutation and RPC operations on the GUI thread. The [MCP handoff](Mcp.md#dispatch-and-registration) follows this rule.

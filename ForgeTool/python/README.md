# ForgeTool Python client

Install with `python -m pip install ./ForgeTool/python` from the repository root. Python 3.10 or later and the official MCP SDK are required. Install `h5py` for analysis and SIL tests.

Start ForgeTool independently with `FORGETOOL_MCP_TOKEN` set to a random secret of at least 32 characters. Use the same environment variable in the script. The desktop and `ForgeTool/build/debug/ForgeTool --headless` both provide the loopback endpoint at `http://127.0.0.1:8765/mcp`. Run one server at a time. Headless mode runs the same connection, RPC, DAQ and MCP polling loop without a display. SIGINT and SIGTERM request shutdown.

## Attach to a session

```python
from forgetool import Client

with Client(timeout=10) as ft:
    print(ft.comm.List())
    dev = ft.comm.Device("tcp:127.0.0.1:5001")
    print(dev.Status(), dev.rpc.Services())
    print(dev.rpc.Describe("GetModel"))
    print(dev.rpc.Invoke("GetModel"))
```

Client entry initializes MCP only. Client exit releases the Python connection. Device sessions, dashboards and acquisition remain under ForgeTool control. Use a connection ID or an unambiguous product name. Status includes identification, schema resolution, session number and RX/TX totals and rates. Reacquire the device after reconnecting.

Use `ft.comm.usb.Discover()`, `ft.comm.usb.Connect(id)`, `ft.comm.tcp.Connect(address, port)` and `ft.comm.tcp.Disconnect(dev)` for explicit connection management. Automatic schema lookup runs on connection. Use `dev.rpc.Load(path)` for a local schema with the dashboard closed and RPC idle. `dev.rpc.Search("Get")` searches by substring. `dev.rpc.Describe` reports top-level request and response fields. Use qualified names for ambiguous methods.

RPC returns decoded protobuf JSON. `dev.rpc.Rmw("Pid", args={"type": "PidType_CQ"}, changes={"kp": 0.25})` uses ForgeTool's getter/setter compatibility and identity checks. Use protobuf field names for top-level replacements. Omit args for an empty getter. RMW is not an atomic device-side transaction. Coordinate other writers. `RpcError.record` contains operation status and detail. `Error` covers rejected operations, `Timeout` covers deadlines and `TransportError` covers connection failures. Check `ft.history.Get(operation)` after an uncertain outcome. The client never retries a write.

## MCP namespaces

| Namespace | Operations |
|---|---|
| `ft.comm` | `List`, `Device`, `usb.Discover`, `usb.Connect`, `usb.Disconnect`, `tcp.Connect`, `tcp.Disconnect` |
| `ft.launch` | `List`, `Start(dev)`, `Stop(dev)` |
| `ft.state` | `Summary`, `Gui`, `Comm` |
| `ft.history` | `List(component="", after=0, limit=10)`, `Get(id, diagnostics=True)` |
| `ft.logs` | `List(component="", severity="", id=0, after=0, limit=10)` |
| `dev.rpc` | `Search`, `Services`, `Describe`, `Select`, `Load`, `Invoke`, `Rmw` |
| `dev.daq` | `Status`, `Refresh`, `Signals`, `Streams`, `Select`, `Configure`, `Recent`, `Start`, `Stop`, `Record`, `Arm`, `Capture`, `WaitCapture`, `Export`, `layout.Save`, `layout.Load` |

Use `ft.launch.List()` for active launchables and `ft.launch.Stop(dev)` to close one while retaining the connection. `dev.rpc.Select(name)` changes the inspector selection. `dev.daq.Refresh()` rediscovers streams and waits for synchronization.

## Acquisition

An active compatible dashboard owns DAQ. Use `ft.launch.Start(dev)` explicitly to start it if needed, including in headless mode. `dev.daq.WaitReady()` waits for discovery and synchronization. The current dashboard supports ForgeDriveMC. Stream rates come from the device. Use its RPC configuration for supported rate changes. `Configure(stream, channel, decimation=4)` changes plot decimation only. Recording follows the decoded stream.

```python
with Client() as ft:
    daq = ft.comm.Device("Fdmc").daq
    daq.WaitReady()
    print(daq.Streams(), daq.Signals())
    with daq.Record("experiment.h5", signals=["Cd", "Cq", "Omega"], batches=32, deflate=1):
        import time
        time.sleep(2)
    print(daq.Status())
    daq.Export("capture.h5", stream=0)
```

Use new paths. ForgeTool resolves relative paths from its working directory, including schemas and layouts. Recording accepts stream numbers and unique signal names or `(stream, channel)` pairs. Omitting both uses the current selection. Selection persists for snapshots. Deflate ranges from 0 to 9. Use `id = daq.Start(path)` and `daq.Stop(id)` for explicit control. The context waits for finalization on normal and exceptional exits. A lost server connection can prevent cleanup. Ending a script does not stop an energized motor.

`Signals()` includes missing samples, discontinuities, display skips, rate and codec metadata. `Status()` reports recording, elapsed time, queue use, accepted, written and dropped rows. `Recent(stream, channel, limit=16)` returns bounded diagnostics. For bulk analysis read HDF5 directly. Use `daq.Arm`, `daq.Capture`, `daq.WaitCapture` and `daq.Export` for single-shot capture. `layout.Save` and `layout.Load` operate on scope settings. Window rendering and docking require the desktop.

See [ForgeDriveMC examples](examples_fdmc.py). Run `python -m unittest discover ForgeTool/python` for local tests. Set `FORGETOOL_TEST_SIL=1` only with an isolated ForgeDriveMC host simulator on port 5001 and an idle ForgeTool server. The integration test changes simulated settings, records files and disconnects.

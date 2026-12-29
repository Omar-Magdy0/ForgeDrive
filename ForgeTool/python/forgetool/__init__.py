"""Synchronous control of a running ForgeTool instance."""
from __future__ import annotations

import json
import os
import time
from contextlib import ExitStack, asynccontextmanager, contextmanager
from datetime import timedelta
from pathlib import Path
from typing import Any, Callable, Iterator, Mapping, Sequence

import anyio
import httpx
from anyio.from_thread import start_blocking_portal
from mcp import ClientSession
from mcp.client.streamable_http import streamable_http_client

Object = dict[str, Any]
Signal = str | tuple[int, int]


class Error(RuntimeError):
    """ForgeTool rejected an operation or reported a failure."""


class TransportError(Error):
    """The server could not be reached or the outcome is uncertain."""


class Timeout(Error):
    """The deadline expired. Check operation history before retrying."""


class RpcError(Error):
    def __init__(self, record: Object):
        self.record = record
        super().__init__(f"RPC {record['operation']} {record['status']}: {record.get('detail', '')}")


class Client:
    def __init__(self, token: str | None = None, *, timeout: float = 10):
        if timeout <= 0:
            raise ValueError("Expected positive timeout")
        self.timeout = timeout
        self.token = token or os.getenv("FORGETOOL_MCP_TOKEN")
        self.comm = Comm(self)
        self.launch = Launch(self)
        self.state = State(self)
        self.history = History(self)
        self.logs = Logs(self)
        self._stack = ExitStack()
        self._open = False

    @asynccontextmanager
    async def _Connect(self):
        headers = {"Authorization": f"Bearer {self.token}"}
        async with httpx.AsyncClient(headers=headers, trust_env=False, timeout=self.timeout) as http:
            async with streamable_http_client("http://127.0.0.1:8765/mcp", http_client=http) as streams:
                async with ClientSession(*streams[:2], read_timeout_seconds=timedelta(seconds=self.timeout)) as session:
                    await session.initialize()
                    yield session

    def __enter__(self) -> Client:
        if self._open or not self.token:
            raise Error("Client already open" if self._open else "Set FORGETOOL_MCP_TOKEN")
        try:
            self._portal = self._stack.enter_context(start_blocking_portal())
            self._session = self._stack.enter_context(self._portal.wrap_async_context_manager(self._Connect()))
        except Exception as exc:
            self._stack.close()
            raise TransportError("Cannot initialize ForgeTool MCP") from exc
        self._open = True
        return self

    def __exit__(self, *exc: Any) -> None:
        self._open = False
        self._stack.close()

    def Call(self, tool: str, action: str, **args: Any) -> Any:
        if not self._open:
            raise Error("Client closed")
        async def Invoke():
            with anyio.fail_after(self.timeout):
                return await self._session.call_tool(tool, {"action": action, **args})
        try:
            result = self._portal.call(Invoke)
            text = result.content[0].text
        except TimeoutError as exc:
            raise Timeout(f"{tool}/{action} timed out") from exc
        except Exception as exc:
            raise TransportError(f"{tool}/{action} failed: {exc}") from exc
        if result.isError:
            raise Error(text)
        try:
            return json.loads(text)
        except ValueError as exc:
            raise TransportError(f"Invalid {tool}/{action} response") from exc

    def _Page(self, tool: str, action: str, **args: Any) -> list[Any]:
        items = []
        offset = 0
        while True:
            page = self.Call(tool, action, offset=offset, limit=12, **args)
            items.extend(page["items"])
            if "next" not in page:
                return items
            offset = page["next"]

    def _Wait(self, read: Callable[[], Any], label: str, timeout: float | None = None) -> Any:
        deadline = time.monotonic() + (self.timeout if timeout is None else timeout)
        while True:
            result = read()
            if result is not None:
                return result
            if time.monotonic() >= deadline:
                raise Timeout(label)
            time.sleep(0.02)


class State:
    def __init__(self, client: Client):
        self.client = client

    def Summary(self) -> Object:
        return self.client.Call("state", "summary")

    def Gui(self) -> Object:
        return self.client.Call("state", "gui")

    def Comm(self) -> Object:
        return self.client.Call("state", "comm")


class History:
    def __init__(self, client: Client):
        self.client = client

    def Get(self, id: int, *, diagnostics: bool = False) -> Object:
        return self.client.Call("history", "get", id=id, diagnostics=diagnostics)

    def List(self, *, component: str = "", after: int = 0, limit: int = 10) -> list[str]:
        return self.client.Call("history", "list", after=after, limit=limit,
                                **({"component": component} if component else {}))


class Logs:
    def __init__(self, client: Client):
        self.client = client

    def List(self, *, component: str = "", severity: str = "", id: int = 0,
             after: int = 0, limit: int = 10) -> list[str]:
        filters = {key: value for key, value in {"component": component, "severity": severity}.items() if value}
        return self.client.Call("logs", "list", id=id, after=after, limit=limit, **filters)


class Launch:
    def __init__(self, client: Client):
        self.client = client

    def List(self) -> list[str]:
        return self.client._Page("launch", "list")

    def Start(self, device: Device) -> None:
        if device.client is not self.client:
            raise Error("Device belongs to another client")
        device._Call("launch", "start")

    def Stop(self, device: Device) -> None:
        if device.client is not self.client:
            raise Error("Device belongs to another client")
        device._Call("launch", "stop")


class Tcp:
    def __init__(self, comm: Comm):
        self.comm = comm

    def Connect(self, address: str, port: int) -> Device:
        return self.comm._ConnectDevice("tcp/connect", address=address, port=port)

    def Disconnect(self, device: Device) -> None:
        if device.client is not self.comm.client:
            raise Error("Device belongs to another client")
        device._Call("comm", "tcp/disconnect")


class Usb:
    def __init__(self, comm: Comm):
        self.comm = comm

    def Discover(self) -> list[Object]:
        return self.comm.client._Page("comm", "usb/discover")

    def Connect(self, id: str) -> Device:
        return self.comm._ConnectDevice("usb/connect", id=id)

    def Disconnect(self, device: Device) -> None:
        if device.client is not self.comm.client:
            raise Error("Device belongs to another client")
        device._Call("comm", "usb/disconnect")


class Comm:
    def __init__(self, client: Client):
        self.client = client
        self.tcp = Tcp(self)
        self.usb = Usb(self)

    def List(self) -> list[str]:
        return self.client._Page("comm", "list")

    def Device(self, name: str) -> Device:
        states = self.client.state.Summary().get("rpc", {})
        matches = [name] if name in states else [key for key, value in states.items() if value["product"] == name]
        if len(matches) != 1:
            raise Error(f"Unknown or ambiguous device {name!r}")
        if "session" not in states[matches[0]]:
            raise Error("Update ForgeTool to use this client")
        return Device(self.client, matches[0], states[matches[0]]["session"])

    def _ConnectDevice(self, action: str, **args: Any) -> Device:
        id = self.client.Call("comm", action, **args)["id"]
        def Attached():
            state = self.client.state.Summary().get("rpc", {}).get(id)
            if state and not state["loading"] and not state["busy"] and state["identification"] != "Identifying":
                if "session" not in state:
                    raise Error("Update ForgeTool to use this client")
                return Device(self.client, id, state["session"])
        return self.client._Wait(Attached, f"Connecting {id}")


class Device:
    def __init__(self, client: Client, id: str, session: int):
        self.client, self.id, self.session = client, id, session
        self.rpc = Rpc(self)
        self.daq = Daq(self)

    def Status(self) -> Object:
        state = self.client.state.Summary().get("rpc", {}).get(self.id)
        if not state or state["session"] != self.session:
            raise Error(f"Stale device {self.id}")
        return state

    def _Call(self, tool: str, action: str, **args: Any) -> Any:
        self.Status()
        return self.client.Call(tool, action, id=self.id, **args)


class Rpc:
    def __init__(self, device: Device):
        self.device = device

    def Select(self, name: str) -> None:
        self.device._Call("rpc", "select", name=name)

    def Load(self, path: str | Path) -> None:
        self.device._Call("rpc", "load", path=str(path))
        def Loaded():
            state = self.device.Status()
            if not state["loading"]:
                if state["resolution"] != "Manual schema":
                    raise Error(state["resolution"])
                return True
        self.device.client._Wait(Loaded, "Schema loading")

    def Search(self, name: str = ".") -> list[str]:
        self.device.Status()
        return self.device.client._Page("rpc", "search", id=self.device.id, name=name)

    def Services(self) -> list[str]:
        return sorted({name.rsplit(".", 1)[0] for name in self.Search()})

    def Describe(self, name: str) -> Object:
        return self.device._Call("rpc", "describe", name=name)

    def _Invoke(self, action: str, name: str, args: Mapping[str, Any] | None, **extra: Any) -> Object:
        operation = self.device._Call("rpc", action, name=name, args=dict(args or {}), **extra)["operation"]
        def Complete():
            row = self.device.client.history.Get(operation)
            if row["status"] == "pending":
                return None
            if row["status"] != "ok":
                raise RpcError(row)
            try:
                return json.loads(row.get("detail", "{}"))
            except ValueError as exc:
                raise RpcError(row) from exc
        return self.device.client._Wait(Complete, f"RPC {operation} ({name})")

    def Invoke(self, name: str, args: Mapping[str, Any] | None = None) -> Object:
        return self._Invoke("invoke", name, args)

    def Rmw(self, name: str, *, changes: Mapping[str, Any], args: Mapping[str, Any] | None = None) -> Object:
        service, _, resource = name.rpartition(".")
        setter = (service + "." if service else "") + "Set" + resource
        return self._Invoke("rmw", setter, args, changes=dict(changes))


class Layout:
    def __init__(self, device: Device):
        self.device = device

    def Save(self, stream: int, path: str | Path) -> None:
        self.device._Call("daq", "layout/save", stream=stream, path=str(path))

    def Load(self, stream: int, path: str | Path) -> None:
        self.device._Call("daq", "layout/load", stream=stream, path=str(path))


class Daq:
    def __init__(self, device: Device):
        self.device = device
        self.layout = Layout(device)

    def Refresh(self) -> None:
        self._Call("refresh")
        self.WaitReady()

    def _Call(self, action: str, **args: Any) -> Any:
        return self.device._Call("daq", action, **args)

    def Status(self) -> Object:
        return self._Call("status")

    def WaitReady(self) -> None:
        def Ready():
            state = self.Status()["discovery"]
            if state == "failed":
                raise Error("DAQ discovery failed")
            return True if state == "ready" else None
        self.device.client._Wait(Ready, "DAQ discovery")

    def Signals(self) -> list[Object]:
        self.device.Status()
        return self.device.client._Page("daq", "signals", id=self.device.id)

    def Streams(self) -> dict[int, str]:
        return {s["stream"]: s["name"] for s in self.Signals()}

    def Select(self, stream: int, channel: int, enabled: bool = True) -> None:
        self._Call("select", stream=stream, channel=channel, enabled=int(enabled))

    def Configure(self, stream: int, channel: int, *, decimation: int = 1, enabled: bool = True,
                  mode: int = 0, edge: int = 0, level: float = 0, hysteresis: float = 0,
                  preUs: int = 100000, postUs: int = 0, holdoffUs: int = 0) -> None:
        self._Call("configure", stream=stream, channel=channel, enabled=int(enabled),
                   decimation=decimation, mode=mode, edge=edge, level=level, hysteresis=hysteresis,
                   preUs=preUs, postUs=postUs, holdoffUs=holdoffUs)

    def Arm(self, stream: int, channel: int, *, level: float, rising: bool = True,
            preUs: int = 100000, postUs: int = 0, hysteresis: float = 0, decimation: int = 1) -> None:
        self.Configure(stream, channel, mode=3, edge=int(not rising), level=level, preUs=preUs,
                       postUs=postUs, hysteresis=hysteresis, decimation=decimation)

    def Capture(self, stream: int) -> str:
        return self._Call("capture", stream=stream)["status"]

    def WaitCapture(self, stream: int, timeout: float | None = None) -> None:
        def Complete():
            state = self.Capture(stream)
            if state == "live":
                raise Error("Trigger inactive")
            return True if state == "complete" else None
        self.device.client._Wait(Complete, "Trigger capture", timeout)

    def Recent(self, stream: int, channel: int, limit: int = 16) -> list[Object]:
        return self._Call("recent", stream=stream, channel=channel, limit=limit)

    def Export(self, path: str | Path, stream: int = 0) -> None:
        self._Call("export", stream=stream, path=str(path))
        def Done():
            state = self.Status()
            if not state["exporting"]:
                if state["exportError"]:
                    raise Error(state["exportError"])
                return True
        self.device.client._Wait(Done, "Snapshot export")

    def _Selection(self, signals: Sequence[Signal] | None, streams: Sequence[int] | None) -> list[Object]:
        available = self.Signals()
        selected = []
        for stream in streams or ():
            matches = [s for s in available if s["stream"] == stream]
            if not matches:
                raise Error(f"Unknown stream {stream}")
            selected.extend(matches)
        for signal in signals or ():
            matches = [s for s in available if signal in (s["signal"], (s["stream"], s["channel"]))]
            if len(matches) != 1:
                raise Error(f"Unknown or ambiguous signal {signal!r}")
            selected.extend(matches)
        return [{"stream": s["stream"], "channel": s["channel"]} for s in selected]

    def _Recording(self, id: int, active: bool) -> Object:
        def Settled():
            state = self.Status()
            if state["recordingId"] != id:
                raise Error("Recording replaced")
            if not state["busy"]:
                if state["error"]:
                    raise Error(state["error"])
                if state["recording"] != active:
                    raise Error("Unexpected recording state")
                return state
        return self.device.client._Wait(Settled, "Recording transition")

    def Start(self, path: str | Path, *, signals: Sequence[Signal] | None = None,
              streams: Sequence[int] | None = None, batches: int = 8, deflate: int = 0) -> int:
        options = {}
        if signals is not None or streams is not None:
            options["signals"] = self._Selection(signals, streams)
        id = self._Call("start", path=str(path), batches=batches, deflate=deflate, **options)["recordingId"]
        self._Recording(id, True)
        return id

    def Stop(self, recordingId: int) -> Object:
        self._Call("stop", recordingId=recordingId)
        return self._Recording(recordingId, False)

    @contextmanager
    def Record(self, path: str | Path, *, signals: Sequence[Signal] | None = None,
               streams: Sequence[int] | None = None, batches: int = 8, deflate: int = 0) -> Iterator[Daq]:
        id = self.Start(path, signals=signals, streams=streams, batches=batches, deflate=deflate)
        try:
            yield self
        finally:
            self.Stop(id)

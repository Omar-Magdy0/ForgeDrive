"""Run with Python MCP SDK 2.x against an idle ForgeTool with MCP enabled."""
import asyncio
import json
import os
import re
import socket
import threading
import time
from pathlib import Path

import httpx2
from mcp.client.session import ClientSession
from mcp.client.streamable_http import streamable_http_client

URL = "http://127.0.0.1:8765/mcp"


def frame(payload):
    data = bytearray(payload)
    code = len(data)
    for index in reversed(range(len(data))):
        if not data[index]:
            data[index] = code - index
            code = index
    header = bytes([0, 120, len(data), code + 1])
    crc = 255
    for value in header[1:]:
        crc ^= value
        for _ in range(8):
            crc = ((crc << 1) ^ (0x2F if crc & 128 else 0)) & 255
    return header + bytes([crc ^ 255 or 255]) + data


def identify(fingerprint, product=b"Fdmc"):
    encoded = bytearray()
    while fingerprint >= 128:
        encoded.append((fingerprint & 127) | 128)
        fingerprint >>= 7
    encoded.append(fingerprint)
    return frame(bytes([96, 31, 1, 0, 16]) + encoded + bytes([34, len(product)]) + product)


def schema_fingerprint(path):
    source = Path(path).read_text()
    return int(re.search(r"SchemaFingerprint = (0x[0-9a-f]+)", source)[1], 16)


def simulate(listener):
    with listener.accept()[0] as conn, conn.makefile("rb") as stream:
        header = stream.read(5)
        payload = stream.read(header[2])
        assert payload[:2] == bytes([96, 31])
        fingerprint = schema_fingerprint("ForgeDriveMC/build/host/debug/Fdmc/Fdmc.rpc.h")
        conn.sendall(identify(fingerprint))
        header = stream.read(5)
        payload = stream.read(header[2])
        # An empty registry leaves the interactive RPC slot available.
        assert header[1] == 120 and payload[:2] == bytes([64, 31])
        conn.sendall(header + payload)
        header = stream.read(5)
        payload = stream.read(header[2])
        assert header[1] == 120 and payload[0] == 13
        conn.sendall(header + payload)
        for method, respond in ((13, False), (13, True), (8000, True), (13, False)):
            header = stream.read(5)
            payload = stream.read(header[2])
            assert payload[0] == method & 255
            if respond:
                conn.sendall(header + payload)
        stream.read()


async def verify(listener):
    headers = {"Authorization": "Bearer " + os.environ["FORGETOOL_MCP_TOKEN"]}
    async with httpx2.AsyncClient(headers=headers) as http:
        assert (await http.post(URL, headers={"Origin": "https://example.org"})).status_code == 403
        assert (await http.post(URL, headers={"Authorization": "Bearer invalid"})).status_code == 401
        assert (await http.post(URL, headers={"Host": "example.org"})).status_code == 403
        assert (await http.get(URL)).status_code == 405
        bad = await http.post(URL, headers={"Accept": "application/json, text/event-stream", "Content-Type": "application/json"}, content=b"{")
        assert bad.json()["error"]["code"] == -32700
        async with streamable_http_client(URL, http_client=http) as streams, ClientSession(*streams) as session:
            await session.initialize()
            tools = (await session.list_tools()).tools
            serialize = lambda value: json.dumps(value, separators=(",", ":"))
            print("definitions", len(serialize([t.model_dump(by_alias=True, exclude_none=True) for t in tools])))
            for tool in tools:
                print(tool.name, len(serialize(tool.input_schema)), tool.input_schema)
                assert tool.input_schema["required"] == ["action"]
                assert tool.input_schema["properties"]["action"]["type"] == "string"
            async def call(tool, action, fail=False, **args):
                result = await session.call_tool(tool, {"action": action, **args})
                text = result.content[0].text
                print(tool, action, len(text), text)
                assert bool(result.is_error) == fail
                return text if fail else json.loads(text)

            assert {t.name for t in tools} == {"comm", "launch", "rpc", "state", "logs", "history", "daq"}
            schemas = {tool.name: tool.input_schema for tool in tools}
            assert set(schemas["comm"]["properties"]["action"]["enum"]) == {
                "list", "usb/discover", "usb/connect", "usb/disconnect", "tcp/connect", "tcp/disconnect"
            }
            assert {"layout/save", "layout/load"} <= set(schemas["daq"]["properties"]["action"]["enum"])
            assert set(schemas["state"]["properties"]["action"]["enum"]) == {"summary", "gui", "comm"}
            assert (await call("comm", "list"))["items"] == []
            assert (await call("state", "gui"))["windows"] == []
            assert "Expected" in await call("state", "unknown", fail=True)
            assert "Unexpected" in await call("state", "comm", id="usb:1:2", fail=True)
            assert "limit" in await call("comm", "list", limit=33, fail=True)
            assert "Unexpected" in await call("comm", "list", host="127.0.0.1", fail=True)
            assert "port" in await call("comm", "tcp/connect", address="127.0.0.1", fail=True)
            assert "address" in await call("comm", "tcp/connect", port=5001, fail=True)
            assert "Unexpected" in await call("comm", "usb/connect", address="127.0.0.1", fail=True)
            assert "interface" in await call("comm", "usb/connect", id="tcp:127.0.0.1:5001", fail=True)
            assert "interface" in await call("comm", "tcp/disconnect", id="usb:1:2", fail=True)
            assert "Expected" in await call("comm", "connect", fail=True)
            discovered = await call("comm", "usb/discover", limit=1)
            assert len(discovered["items"]) <= 1
            assert all(device["id"].startswith("usb:") for device in discovered["items"])
            port = listener.getsockname()[1]
            connection = (await call("comm", "tcp/connect", address="127.0.0.1", port=port))["id"]
            assert (await call("comm", "list"))["items"] == [connection]
            comm = await call("state", "comm")
            assert comm["interfaces"] == ["usb", "tcp"] and comm["connections"] == [connection]
            assert "interface" in await call("comm", "usb/disconnect", id=connection, fail=True)
            async def wait_resolved(device):
                for _ in range(100):
                    state = (await call("state", "summary"))["rpc"].get(device, {})
                    if state.get("resolution") == "Resolved":
                        return
                    await asyncio.sleep(0.02)
                raise AssertionError(state)

            await wait_resolved(connection)
            assert (await call("launch", "list"))["items"] == []
            assert (await call("state", "gui"))["windows"] == []
            assert (await call("rpc", "search", id=connection, name="GetPid"))["items"]
            await call("launch", "start", id=connection)
            assert (await call("launch", "list"))["items"] == [connection]
            gui = await call("state", "gui")
            assert gui["page"] == "Connections" and gui["tab"] in ("USB", "TCP")
            assert len(gui["windows"]) == 1
            window = gui["windows"][0]
            assert window["id"] == connection and window["title"] == "ForgeDriveMC:" + connection
            assert isinstance(window["visible"], bool)
            assert gui.get("focused") in (None, "ForgeDrive", window["title"])
            async def wait_daq():
                for _ in range(50):
                    status = await call("daq", "status", id=connection)
                    if status["discovery"] == "ready":
                        return
                    await asyncio.sleep(.02)
                raise AssertionError(status)

            await wait_daq()
            async def fallback(reply, expected):
                with socket.socket() as peer:
                    peer.bind(("127.0.0.1", 0))
                    peer.listen()
                    peer.settimeout(2)
                    other = (await call("comm", "tcp/connect", address="127.0.0.1", port=peer.getsockname()[1]))["id"]
                    with peer.accept()[0] as client, client.makefile("rb") as stream:
                        assert stream.read(9)[5:7] == bytes([96, 31])
                        if reply:
                            client.sendall(reply)
                        if expected:
                            for _ in range(50):
                                state = (await call("state", "summary"))["rpc"][other]
                                if expected in state["identification"] + state["resolution"]:
                                    break
                                await asyncio.sleep(.02)
                            else:
                                raise AssertionError(state)
                            assert (await call("launch", "list"))["items"] == [connection]
                            assert (await call("rpc", "search", id=other, name="GetDeviceInfo"))["items"]
                            assert (await call("rpc", "search", id=connection, name="GetPid"))["items"]
                        await call("comm", "tcp/disconnect", id=other)

            await fallback(None, None)
            await fallback(None, "timeout")
            await fallback(frame(bytes([0, 0, 96, 31, 1, 0, 2])), "Method not found")
            await fallback(identify(0), "Schema fingerprint mismatch")
            bootstrap = schema_fingerprint("fdlib/middleware/generated/FdDev.rpc.h")
            await fallback(identify(bootstrap), "Schema fingerprint mismatch")
            await fallback(identify(bootstrap, b"FdDev"), "unknown product")
            fingerprint = (await call("state", "summary"))["rpc"][connection]["fingerprint"]
            assert fingerprint == schema_fingerprint("ForgeDriveMC/build/host/debug/Fdmc/Fdmc.rpc.h")
            await fallback(identify(fingerprint, b"Other"), "Schema missing")
            with socket.socket() as peer:
                peer.bind(("127.0.0.1", 0))
                peer.listen()
                peer.settimeout(2)
                other = (await call("comm", "tcp/connect", address="127.0.0.1", port=peer.getsockname()[1]))["id"]
                with peer.accept()[0] as client, client.makefile("rb") as stream:
                    client.settimeout(2)
                    assert stream.read(9)[5:7] == bytes([96, 31])
                    client.sendall(identify(fingerprint))
                    await wait_resolved(other)
                    assert (await call("launch", "list"))["items"] == [connection]
                    await call("launch", "start", id=other)
                    registry = stream.read(9)
                    assert registry[5:7] == bytes([64, 31])
                    client.sendall(registry)
                    assert (await call("launch", "list"))["items"] == sorted([connection, other])
                    await call("rpc", "select", id=other, name="GetPid")
                    state = (await call("state", "summary"))["rpc"]
                    assert state[other]["selected"] == "Fdmc.Fdmc.GetPid"
                    assert state[connection]["selected"] != state[other]["selected"]
                    await call("comm", "tcp/disconnect", id=other)
                    assert (await call("launch", "list"))["items"] == [connection]

            query = {"id": connection, "name": "Pid"}
            matches = await call("rpc", "search", **query)
            assert matches["items"] == sorted(matches["items"])
            assert matches == await call("rpc", "search", **query)
            assert (await call("rpc", "search", limit=1, **query))["next"] == 1
            assert "No RPC" in await call("rpc", "describe", fail=True, **query)
            assert "n" in (await call("rpc", "describe", id=connection, name="GetPid"))["args"]
            await call("rpc", "select", id=connection, name="GetFault")
            request = {"id": connection, "name": "Fdmc.GetPid"}
            await call("rpc", "invoke", fail=True, **request)
            await call("rpc", "invoke", args={"unknown": 1}, fail=True, **request)
            operation = (await call("rpc", "invoke", args={}, **request))["operation"]
            await asyncio.sleep(.2)
            assert (await call("state", "summary"))["rpc"][connection]["selected"] == "Fdmc.Fdmc.GetFault"
            success = await call("history", "get", id=operation)
            assert success["status"] == "ok" and json.loads(success["args"]) == {}
            started = time.monotonic()
            failed = (await call("rpc", "invoke", args={}, **request))["operation"]
            await asyncio.sleep(.15)
            failure = await call("history", "get", id=failed, diagnostics=True)
            assert failure["status"] == "timeout" and "timeout" in failure["diagnostic"]
            print("timeout observed after", round(time.monotonic() - started, 3), "s")
            assert len(await call("history", "list", component="RPCTool", after=operation, limit=1)) == 1
            assert len(await call("logs", "list", id=operation, severity="INFO")) == 1
            assert len(await call("logs", "list", id=failed, component="RPCTool", severity="ERR")) == 1
            await call("launch", "stop", id=connection)
            assert (await call("rpc", "search", **query)) == matches
            generic = (await call("rpc", "invoke", args={}, **request))["operation"]
            for _ in range(50):
                result = await call("history", "get", id=generic)
                if result["status"] != "pending":
                    break
                await asyncio.sleep(.02)
            assert result["status"] == "ok"
            await call("launch", "start", id=connection)
            await wait_daq()
            pending = (await call("rpc", "invoke", args={}, **request))["operation"]
            await call("comm", "tcp/disconnect", id=connection)
            await asyncio.sleep(.05)
            assert (await call("history", "get", id=pending))["status"] == "transport"
            assert (await call("state", "gui"))["windows"] == []
            assert (await call("state", "comm"))["connections"] == []


if __name__ == "__main__":
    with socket.socket() as server:
        server.bind(("127.0.0.1", 0))
        server.listen()
        threading.Thread(target=simulate, args=(server,), daemon=True).start()
        asyncio.run(verify(server))

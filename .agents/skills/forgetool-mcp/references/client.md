# Local MCP client

Run the examples in one Python 3 session with `FORGETOOL_MCP_TOKEN` available privately. Use the literal loopback URL, JSON POST and no Origin header. This client uses only the standard library. The server returns JSON even though the Accept header also advertises event streams.

```python
import json
import os
import time
import urllib.request

version = "2025-06-18"
client = urllib.request.build_opener(urllib.request.ProxyHandler({}))
headers = {
    "Authorization": "Bearer " + os.environ["FORGETOOL_MCP_TOKEN"],
    "Content-Type": "application/json",
    "Accept": "application/json, text/event-stream",
    "MCP-Protocol-Version": version,
}
request_id = 0

def send(method, params, notification=False):
    global request_id
    message = {"jsonrpc": "2.0", "method": method, "params": params}
    if not notification:
        request_id += 1
        message["id"] = request_id
    request = urllib.request.Request(
        "http://127.0.0.1:8765/mcp", json.dumps(message).encode(), headers
    )
    with client.open(request, timeout=8) as response:
        if notification:
            if response.status != 202:
                raise RuntimeError(response.status)
            return
        reply = json.load(response)
    if "error" in reply:
        raise RuntimeError(reply["error"])
    return reply["result"]

def tool(service, action, **fields):
    result = send("tools/call", {
        "name": service, "arguments": {"action": action, **fields}
    })
    text = result["content"][0]["text"]
    if result.get("isError"):
        raise RuntimeError(text)
    return json.loads(text)

server = send("initialize", {
    "protocolVersion": version, "capabilities": {},
    "clientInfo": {"name": "ForgeDrive client", "version": "1"},
})
send("notifications/initialized", {}, notification=True)
tools = send("tools/list", {})["tools"]
print(server["serverInfo"], [t["name"] for t in tools])
send("ping", {})
```

Inspect `tools` for live schemas. The helper raises on protocol errors and tool failures before decoding the JSON text. Use distinct Python parameter names so that the RPC field `name` can pass through unchanged.

## Inspect the session

```python
def items(service, action="list", **fields):
    offset = 0
    while True:
        page = tool(service, action, offset=offset, limit=32, **fields)
        yield from page["items"]
        if "next" not in page:
            return
        offset = page["next"]

print(list(items("comm")))
print(list(items("launch")))
print(tool("state", "gui"))
```

## Read a setpoint

Use this example only for a requested read on the verified host dashboard. Substitute the actual active ID for another target. Check that the selected getter has an empty request before sending.

```python
device = "tcp:127.0.0.1:5001"
if device not in items("launch"):
    raise RuntimeError("Dashboard missing")
methods = list(items("rpc", "search", id=device, name="Setpoint"))
method = "Fdmc.Fdmc.GetSetpoint"
if method not in methods:
    raise RuntimeError(methods)
schema = tool("rpc", "describe", id=device, name=method)
if schema["args"] != {} or schema["returns"] != "Fdmc.Setpoint":
    raise RuntimeError(schema)
operation = tool("rpc", "invoke", id=device, name=method, args={})["operation"]
deadline = time.monotonic() + 10
while True:
    record = tool("history", "get", id=operation, diagnostics=True)
    if record["status"] != "pending":
        break
    if time.monotonic() >= deadline:
        raise TimeoutError(f"Operation {operation} still pending")
    time.sleep(0.2)
if record["status"] != "ok":
    raise RuntimeError(record)
print(operation, json.loads(record["detail"]))
```

## All retained operations

A list without a positive cursor returns the newest rows. Even `after=0` uses this behavior. For a full page, retrieve operation 1 separately if retained, then page forward from 1. This handles gaps caused by eviction while pending operations remain. The first record is a detail object and the list rows are strings. For a consistent display, fetch each requested ID with `history get`.

```python
def history_ids():
    latest = tool("history", "list", limit=32)
    if len(latest) < 32:
        return [int(row.split()[0]) for row in latest]
    last = int(latest[-1].split()[0])
    ids = []
    try:
        tool("history", "get", id=1)
    except RuntimeError as error:
        if not str(error).startswith("Unknown operation"):
            raise
    else:
        ids.append(1)
    cursor = 1
    while cursor < last:
        page = tool("history", "list", after=cursor, limit=32)
        if not page:
            break
        cursor = int(page[-1].split()[0])
        ids.extend(int(row.split()[0]) for row in page if int(row.split()[0]) <= last)
    return ids

for number in history_ids():
    print(tool("history", "get", id=number, diagnostics=True))
```

For a quick overview, print the list rows directly. They include the recorded time. For a long session, keep the timestamp from each list row when joining details by ID. If records are evicted during collection, report the available range.

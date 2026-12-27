# Verify ForgeTool

Use the [desktop build workflow](../Build.md) from the repository root. Record the selected configuration, exit code and run report. A successful build establishes compilation and linkage. The standalone checks and loopback test exercise different runtime boundaries.

## Build and run the checks

Build the Debug desktop target and run the standalone checks. Before the final command, start `ForgeTool/build/debug/ForgeTool` in a graphical session with [MCP enabled](Mcp.md#enable-local-access). Run the Python client in another terminal with the same token and MCP SDK 2.x installed.

```sh
python3 tools/fd.py ForgeTool build
g++ -std=c++23 -DFONTS_DIR='"thirdparty/fonts"' -DETL_THROW_EXCEPTIONS -Ithirdparty/etl/include -Ithirdparty/imgui -Ithirdparty/implot \
  -Ithirdparty/fonts/FontAwesome7 -Ifdlib/host/comm -Ifdlib/fd -Ifdlib/middleware/Fdrpc \
  -Ifdlib/middleware/generated -Ifdlib -Ifdlib/driver ForgeTool/test/RpcLookup.cpp -lprotobuf -o /tmp/forge-lookup
/tmp/forge-lookup
g++ -std=c++23 -IForgeTool -Ithirdparty/glaze/include ForgeTool/test/McpRegistration.cpp ForgeTool/build/debug/CMakeFiles/ForgeTool.dir/Mcp.cpp.o -pthread -o /tmp/forge-registration
/tmp/forge-registration
python3 ForgeTool/test/check_mcp.py
```

Use an idle instance for the loopback check. The client prints compact serialized byte counts for tool definitions, individual schemas and text results. Its simulated device listens on an ephemeral loopback port, echoes the first request and withholds the second reply to exercise timeout reporting.

| Check | Expected observation |
|---|---|
| [Lookup fixture](@${fdBase}$@/ForgeTool/test/RpcLookup.cpp) | A duplicate short name has two sorted matches. A service-qualified or fully qualified name resolves one method. A missing name yields no match. |
| [Registration fixture](@${fdBase}$@/ForgeTool/test/McpRegistration.cpp) | A standalone server accepts a handler and rejects a duplicate name. |
| [MCP loopback](@${fdBase}$@/ForgeTool/test/check_mcp.py) | Invalid credentials, host, origin and arguments fail. A direct call preserves the selected method. Check interface-specific actions, active connections and open windows. The first response completes the operation. The second expires after the 100 ms deadline, with history and logs correlating the failure. |
| [Host middleware suite](../Verification.md#existing-host-infrastructure) | RPC dispatch, framing and DAQ tests exercise the shared contracts. The DAQ tests include the desktop receiver in isolation. |

The echo test checks routing and correlation. It sends an empty argument object and receives a payload that parses as an empty result. It cannot establish the meaning of a motor parameter or verify the firmware handler.

## Inspect a device session

Use a compatible simulator or an approved test device. Check the source schema against the deployed registry before sending a command. Record the connection ID, device build and schema revision alongside the result.

1. Connect and start the dashboard twice. Verify that the same connection has one active launchable. With two endpoints, verify that selections and busy flags are independent.
2. Search for `GetPid`. Select the speed controller and check the generated input and return fields against [the schema](FdrpcTool.md#follow-getpid). Compare the displayed gains with the known configuration.
3. Leave a different GUI method selected. Invoke `GetPid` through MCP and inspect the operation. Verify that the selected method and its edits survive the call.
4. With a simulator response delayed by less than 100 ms, start a second call on the same connection. Expect a busy error. Let the first reply arrive while the window is minimized and inspect completion.
5. Disconnect while a request is pending. Verify that the dashboard closes, the pending operation finishes with a transport error and the connection disappears from the active list.

For a new device family, repeat the checks with its own schema and dashboard. Exercise missing imports, mismatched schemas and duplicate method names. Confirm that the custom controls and the generic inspector share request tracking. For live DAQ, also verify descriptor discovery, changing samples and recovery after loss. See the [current integration gap](FdrpcTool.md#daq-discovery).

Record simulator and hardware observations separately. The loopback fixture provides no USB or physical-device evidence.

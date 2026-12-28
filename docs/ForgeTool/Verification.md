# Verify ForgeTool

Use the [desktop build workflow](../Build.md) from the repository root. Record the selected configuration, exit code and run report. A successful build establishes compilation and linkage. The standalone checks and loopback test exercise different runtime boundaries.

## Build and run the checks

Build the Debug desktop target and run the standalone checks. Build the host Debug firmware to provide the generated Fdmc.rpc.h fingerprint for the loopback peer. Start ForgeTool in a graphical session with [MCP enabled](Mcp.md#enable-local-access). Run the Python client with the same token and MCP SDK 2.x installed.

```sh
python3 tools/fd.py ForgeTool build
g++ -std=c++23 -DFONTS_DIR='"thirdparty/fonts"' -DETL_THROW_EXCEPTIONS -Ithirdparty/etl/include -Ithirdparty/imgui -Ithirdparty/implot \
  -Ithirdparty/fonts/FontAwesome7 -Ifdlib/host/comm -Ifdlib/fd -Ifdlib/middleware/Fdrpc \
  -Ifdlib/middleware/generated -Ifdlib -Ifdlib/driver -Ifdlib/middleware ForgeTool/test/RpcLookup.cpp ForgeTool/FdrpcSession.cpp fdlib/middleware/generated/Fdrpc.pb.cc -pthread -lprotoc -lprotobuf -lz -o /tmp/forge-lookup
/tmp/forge-lookup ForgeDriveMC/build/host/debug/Fdmc/Fdmc.desc
g++ -std=c++23 -IForgeTool -Ithirdparty/glaze/include ForgeTool/test/McpRegistration.cpp ForgeTool/build/debug/CMakeFiles/ForgeTool.dir/Mcp.cpp.o -pthread -o /tmp/forge-registration
/tmp/forge-registration
python3 ForgeTool/test/check_mcp.py
```

Use an idle instance for the loopback check. The client prints compact serialized byte counts for tool definitions, individual schemas and text results. The simulated device advertises product `Fdmc` and the generated application fingerprint, returns an empty DAQ registry and echoes a request. The client checks automatic identification without a window, explicit launch, timeout reporting, generic RPC after close and DAQ rediscovery after reopening. A second peer exercises disconnect during identification, missing schemas, unknown products, fingerprint mismatches, unsupported FdDev and timeouts.

| Check | Expected observation |
|---|---|
| [Lookup fixture](@${fdBase}$@/ForgeTool/test/RpcLookup.cpp) | Descriptor and source discovery return the same handle. A mismatched descriptor falls through to another root or the source. Missing products, mismatches and collisions fail. Concurrent imports share a schema. Different method IDs select distinct versions. Independent sessions exercise an echo, timeout and cancellation. A duplicate short name has two sorted matches. A service-qualified or fully qualified name resolves one method. A missing name yields no match. |
| [Registration fixture](@${fdBase}$@/ForgeTool/test/McpRegistration.cpp) | A standalone server accepts a handler and rejects a duplicate name. |
| [MCP loopback](@${fdBase}$@/ForgeTool/test/check_mcp.py) | Invalid credentials, host, origin and arguments fail. A direct call preserves the selected method. Check interface-specific actions, active connections and open windows. The first response completes the operation. The second expires after the 100 ms deadline, with history and logs correlating the failure. |
| [Host middleware suite](../Verification.md#existing-host-infrastructure) | RPC dispatch, framing and DAQ tests exercise the shared contracts. The DAQ tests include the desktop receiver in isolation. |

The echo test checks routing and correlation. It sends an empty argument object and receives a payload that parses as an empty result. It cannot establish the meaning of a motor parameter or verify the firmware handler.

## Inspect a device session

Use a compatible simulator or an approved test device. Check the source schema against the deployed registry before sending a command. Record the connection ID, device build and schema fingerprint alongside the result.

1. Connect and start the dashboard twice. Verify that the same connection has one active launchable. With two endpoints, verify that selections and busy flags are independent.
2. Search for `GetPid`. Select the speed controller and check the generated input and return fields against [the schema](FdrpcTool.md#follow-getpid). Compare the displayed gains with the known configuration.
3. Leave a different GUI method selected. Invoke `GetPid` through MCP and inspect the operation. Verify that the selected method and its edits survive the call.
4. With a simulator response delayed by less than 100 ms, start a second call on the same connection. Expect a busy error. Let the first reply arrive while the window is minimized and inspect completion.
5. Disconnect while a request is pending. Verify that the dashboard closes, the pending operation finishes with a transport error and the connection disappears from the active list.

For a new device family, repeat the checks with its own schema and dashboard. Exercise missing imports, mismatched schemas and duplicate method names. Confirm that the custom controls and the generic inspector share request tracking. For live DAQ, also verify descriptor discovery, changing samples and recovery after loss. See the [current integration gap](FdrpcTool.md#daq-discovery).

Record simulator and hardware observations separately. The loopback fixture provides no USB or physical-device evidence.

## DAQ recording

Run the host Debug suite with HDF5 enabled. The headless DaqTool tests exercise discovery, independent rates, counter wrap, missing ticks, physical values, selection, display overflow, failed opening and finalization. The concurrent test feeds 100,000 PWM rows and 20,000 XMC rows while changing plot decimation. This is an unpaced codec test.

For a live check, use an isolated SIL device on TCP port 5001. Open its dashboard, inspect daq signals, start recording to a new file, poll status and recent, then change decimation during recording. Stop and wait for busy to clear. Compare accepted and written counts. Read each group's counter, gap and time_ns columns. At a constant rate the timestamp difference should equal the unsigned counter difference times the sample period. Count missing ticks separately from writer drops.

One Debug SIL run on 2026-12-27 used the initial combined plot implementation. The 21.5-second file contained 301,222 PWM rows and 82,317 XMC rows. The writer persisted all 383,539 accepted rows, peaked at 1,385 queued rows and reported zero drops. Readback found 128,679 missing PWM ticks and 3,657 missing XMC ticks. Every recorded interval and gap marker matched the counters. The gaps were present in the decoded stream. This run did not isolate the firmware or transport cause. The 20 recent requests took 6–51 ms including MCP dispatch. These measurements cover the initial integration before splitting the plot groups.

The per-stream Debug build recorded 394,441 PWM and 85,503 XMC rows in 21.4 seconds. The writer drained all 479,944 accepted rows with zero drops and a peak of 1,293 queued rows. Readback found 33,531 missing PWM ticks and 89 missing XMC ticks. All recorded intervals and gap markers matched the counters. During recording, MCP changed PWM decimation to four, exported a PWM capture and queried recent samples. The XMC decimation stayed at one. Reconnecting produced a new registry and resumed decoding. The two runs show variation in upstream loss under SIL scheduling.

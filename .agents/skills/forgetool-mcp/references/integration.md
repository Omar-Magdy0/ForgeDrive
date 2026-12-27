# ForgeTool integration checks

Choose the smallest check that exercises the requested change. Use an existing session for read-only inspection. Use a dedicated session for tests that alter GUI state, disconnect clients or exercise failures.

## Identify the target

On Linux, inspect listeners and existing connections before starting either process.

```sh
ss -lntp '( sport = :8765 or sport = :5001 )'
ss -ntp '( sport = :5001 or dport = :5001 )'
```

- **8765** serves desktop MCP at `http://127.0.0.1:8765/mcp`. **5001** is the default ForgeDriveMC software-in-the-loop (SIL) device transport. Confirm the process executable with `readlink /proc/PID/exe` using the listener PID. A port alone does not identify a build.
- [SilServer.h](../../../../fdlib/driver/host/SilServer.h) defaults to loopback and replaces the previous socket on a new accept. Avoid TCP readiness probes such as `nc -z`. Check the listener passively and reuse the existing ForgeTool connection. If another client owns it, coordinate before taking over.
- For a requested host test, reuse a compatible running simulator. If the port belongs to another process or the running build needs replacement, resolve ownership before stopping anything. Keep the user's session intact.

## Build and launch when needed

Follow [Build.md](../../../../docs/Build.md). Discover commands with `python3 tools/fd.py list` and the relevant build `--help`. Build only the targets needed. Run commands separately from the repository root.

```sh
python3 tools/fd.py ForgeTool build --debug
python3 tools/fd.py ForgeDriveMC build --device host --debug
```

The host build generates its own bindings. For schema or driver work read [CodeGeneration.md](../../../../docs/CodeGeneration.md) and [PlatformOwnership.md](../../../../docs/fdlib/driver/adr/PlatformOwnership.md). Keep operations on each preset sequential. Record the configuration, exit code and `.fd/runs/<run-id>/result.json` from each actual build.

When the host listener is absent, start the existing compatible executable or the newly built one in a separate long-lived process.

```sh
./ForgeDriveMC/build/host/debug/bin/ForgeDriveMC
```

Wait for the listener and inspect startup output if it exits. Start ForgeTool with the private token as described in [SKILL.md](../SKILL.md). Keep the source schemas and imports available. Verify the MCP handshake, then connect to the host and start its dashboard. Check `state summary` for per-device RPC selection and busy state. A listener or dashboard alone cannot establish that firmware dispatch works.

## Validate the integration

Use the [desktop verification guide](../../../../docs/ForgeTool/Verification.md) for the exact standalone build commands and test prerequisites.

| Change | Check |
|---|---|
| MCP registration or transport | Run the registration fixture and inspect `tools/list`. Verify the handler through the normal GUI polling path. |
| RPC lookup or schema loading | Run the lookup fixture. Search and describe the live method. Check the source schema against the build's generated registry before invocation. |
| Connection and launch lifecycle | Verify one launchable per connection, independent state across endpoints and the expected window in `state gui`. Test shutdown and disconnect only on an isolated session. |
| Device dispatch and result rendering | Invoke a documented getter, poll its operation and compare the decoded reply with the dashboard return pane. Check that direct invocation preserves the selected method. |
| Error handling | Use the loopback fixture for rejected arguments, timeout and correlated history and diagnostics. Exercise busy and disconnect behavior on a dedicated simulator. |

For an idle, dedicated ForgeTool instance with the token and MCP SDK 2.x available, run `python3 ForgeTool/test/check_mcp.py`. The fixture controls its own simulated peer on an ephemeral port. It exercises an echoed reply and a withheld reply. It does not need a ForgeDriveMC process.

For a real host dispatch check, use the [setpoint example](client.md#read-a-setpoint). For a typed argument, inspect `Fdmc.Fdmc.GetPid` and use `args={"n": "PidType_Speed"}` as in the [RPC guide](../../../../docs/ForgeTool/FdrpcTool.md#follow-getpid). Compare the returned fields with the requested controller. Avoid hard-coding session values or operation IDs.

## Trace failures and report evidence

- For missing methods, check dashboard attachment, schema imports and case-sensitive lookup. For pending calls, inspect `state summary`, the operation and its diagnostics. Check transport and firmware dispatch separately.
- For adapter changes, trace [Mcp.cpp](../../../../ForgeTool/Mcp.cpp), [ToolRegistration.cpp](../../../../ForgeTool/ToolRegistration.cpp), [FdrpcMcp.cpp](../../../../ForgeTool/FdrpcMcp.cpp) and the [firmware handlers](../../../../ForgeDriveMC/PmsmControl/FdmcRpcDef.cpp). Reuse GUI validation and lifecycle paths. Follow the repository's missing reusable infrastructure rule.
- For acquisition, start with [DAQ](../../../../docs/fdlib/middleware/Daq.md) and check the [desktop integration gap](../../../../docs/ForgeTool/FdrpcTool.md#daq-discovery). A standalone receiver test does not establish live plotting.
- Record the executable, schema revision if known, connection ID, method, operation ID, status and actual response. Distinguish compilation, fixture results, host simulation, GUI observations and hardware evidence. Report unverified paths explicitly.

# RPC dispatch

FDRPC maps a numeric method ID to a nanopb argument descriptor, a synchronous callback and a result descriptor. The caller supplies one complete request and receives a byte count for the reply. Framing, request tracking, timeouts and retry policy belong to the caller.

## API navigation

| Operation | Declaration | Contract |
|---|---|---|
| Define a service | [Fdrpc.proto](../../../fdlib/middleware/Fdrpc/Fdrpc.proto) — `Fdrpc.id`, `Fdrpc.Empty` | [Generate a registry](#generate-a-registry) from the service and its imports. |
| Select a method | [Rpc.h](@${fdBase}$@/fdlib/middleware/Fdrpc/Rpc.h) — `Rpc::Method`, `Rpc::RpcServer<>::validate`, `Rpc::BinarySearch::find` | Borrow a strictly ordered registry with valid descriptors and callbacks. |
| Implement a callback | [Rpc.h](@${fdBase}$@/fdlib/middleware/Fdrpc/Rpc.h) — `FDRPC_DEF`, `Rpc::DispatchStack` | [Provide typed working storage](#dispatch-a-request) and initialize the result. |
| Process a request | [Rpc.h](@${fdBase}$@/fdlib/middleware/Fdrpc/Rpc.h) — `Rpc::RpcServer<>::Dispatch` | [Check both status and reply length](#errors-and-retries). |
| Convert messages | [Rpc.h](@${fdBase}$@/fdlib/middleware/Fdrpc/Rpc.h) — `Rpc::RpcServer<>::Decode`, `Encode`, `Err` | Decode and encode operate on protobuf bodies. `Err` writes a complete RPC error. |
| Interpret IDs and status | [RpcDef.h](@${fdBase}$@/fdlib/middleware/Fdrpc/RpcDef.h) — `Rpc::RpcType`, `Rpc::idRpcType`, `Rpc::DispatchSts`, `Rpc::DispatchStsToString` | [Classify the ID](#wire-format) and translate status values for diagnostics. |

## Wire format

When using [ABF](Abf.md), route service 120 (`AbfId_Rpc`) to RPC after decoding. Each row describes one complete decoded payload. All 16-bit fields are little-endian. The enclosing payload length determines the protobuf body length.

| Message | Bytes 0–1 | Bytes 2–3 | Bytes 4 onward |
|---|---|---|---|
| Request | Method ID | Request ID | Encoded argument |
| Success | Same method ID | Same request ID | Encoded result |
| Error | Zero | Original method ID | Original request ID at 4–5, one status byte at 6 |

Match both IDs before accepting a reply. An empty protobuf body is valid for an empty message. For example, [DAQ discovery](../../../fdlib/middleware/Daq/Daq.proto) calls `GetRegistry` (8000) with `Fdrpc.Empty`. Request 1 is exactly `40 1f 01 00` in hex. A server without that method returns `00 00 40 1f 01 00 02`.

Reserve ID zero for errors. For nonzero IDs, `idRpcType` maps bits 15–13 from 0 through 4 to Call, Notif, Async, Stream and Control, respectively. Values 5–7 yield `RpcType_None`, which shares numeric value zero with `RpcType_Err`. Check the actual ID for zero. Dispatch searches the full ID and implements one synchronous exchange regardless of classification.

There is no version field or schema negotiation in this envelope. Preserve method IDs, protobuf field numbers and meanings across peers. With ABF, the four-byte prefix leaves at most **250 bytes** for either protobuf body.

## Generate a registry

1. Import `Fdrpc.proto` and assign each method an explicit `option (Fdrpc.id)`. Use 1–8191 for ordinary calls. The option is a protobuf `uint32` while the registry uses `uint16_t`. An omitted option defaults to zero.
2. Follow the [generation workflow](../../CodeGeneration.md#rpc-registries). The [plugin](../../../fdlib/middleware/Fdrpc/protoc-gen-fdrpc.py) collects imported services recursively, rejects duplicate IDs across the combined set and emits a sorted `registry` in the output file's stem namespace. Neither the duplicate check nor `validate()` rejects a lone zero ID.
3. Include the generated `.rpc.h`. Each service namespace exposes `Id_<method>`, `MethodTraits<…>::Arg` and `Ret`, and callback declarations. Define each callback once. `FDRPC_DEF(service, method, op)` binds `arg` and `ret` to typed references inside the callback. Return a `Rpc::DispatchSts` from `op`.
4. Construct `Rpc::RpcServer<>` over the registry and call `validate()` before serving requests. It returns `DispatchSts_RegistryInvalid` for missing callbacks, null descriptors or IDs that fail strict ascending order. Dispatch skips this check. Keep the registry and descriptors alive and unchanged for the server's lifetime.

The generated `MaxArgStructSz` and `MaxRetStructSz` bound decoded objects. `MaxArgEncodeSz` and `MaxRetEncodeSz` bound serialized bodies and exclude the RPC prefix. The plugin uses nanopb `_size` constants, so supply bounded message definitions. Check encoded limits against the transport independently of object sizes.

## Dispatch a request

Supply separate input, output, argument and result regions. Align the working regions for all corresponding message types. Dispatch passes their addresses to nanopb and the callback without checking span sizes or alignment. Provide at least seven output bytes and enough space for the largest successful reply including its prefix.

This standalone example uses a single method with empty input and output. The actual message objects provide the required size and alignment. Link the [generated message](../../../fdlib/middleware/generated/Fdrpc.npb.c) and nanopb runtime.

```cpp
#include "Rpc.h"
#include "Fdrpc.npb.h"

Rpc::DispatchSts Ping(Rpc::DispatchStack stack) {
  *reinterpret_cast<Empty *>(stack.ret.data()) = Empty{};
  return Rpc::DispatchSts_Ok;
}

bool CheckPing() {
  const Rpc::Method methods[] = {{1, &Empty_msg, &Empty_msg, Ping}};
  Rpc::RpcServer<> server(methods);
  if (server.validate() != Rpc::DispatchSts_Ok) return false;

  Empty arg{}, ret{};
  Rpc::DispatchStack stack{0, 0,
                           {reinterpret_cast<unsigned char *>(&arg), sizeof arg},
                           {reinterpret_cast<unsigned char *>(&ret), sizeof ret}};
  unsigned char request[] = {1, 0, 7, 0};
  unsigned char reply[7]{};
  size_t written = 0;
  auto status = server.Dispatch(request, reply, stack, written);
  return status == Rpc::DispatchSts_Ok && written == 4 &&
         reply[0] == 1 && reply[1] == 0 && reply[2] == 7 && reply[3] == 0;
}
```

Dispatch fills `id` and `rid` in its copy of the stack. It decodes before calling the handler and encodes the result only on success. Initialize all result fields used by the encoder. A service can report a domain error inside a successful protobuf result.

The callback runs inline in the caller's context. Keep borrowed references local to the call. Use independent working storage for overlapping calls and synchronize shared handler state. The server provides no queue, locking or execution deadline. Retain reply bytes until the transport accepts or copies them.

## Errors and retries

With adequate output storage, a nonzero status can still require a reply. Send exactly `written` bytes when nonzero, including errors.

| Condition | Dispatch result | Callback and reply |
|---|---|---|
| Fewer than four request bytes | `DispatchSts_ExecErr` (3) | No callback, zero bytes written |
| Unknown method | `DispatchSts_NotFound` (2) | No callback, seven-byte error |
| Nanopb decode fails | `DispatchSts_InvalidArg` (1) | No callback, seven-byte error |
| Callback returns a failure | Callback status | Seven-byte error replaces the normal result |
| Nanopb encode fails | `DispatchSts_InternalErr` (4) | Callback already ran, seven-byte error replaces partial output |

**An undersized output span is unsafe.** The current implementation writes the success prefix before checking capacity. If fewer than seven bytes are available, `Err` returns `DispatchSts_InternalErr` without updating `written`. A failed encode can therefore leave a partial count. Enforce capacity before dispatch.

A lost reply or failed encode does not undo callback effects. Dispatch has no duplicate suppression. Decide whether a method can be repeated before retrying it.

## Verification

Run from the repository root using the [verification workflow](../../Verification.md).

```sh
tools/check-generated.sh
python3 tools/fd.py test debug --filter '^RPC '
python3 tools/fd.py test debug --filter '^DAQ discovery|^ABF matches wire'
```

The [RPC suite](@${fdBase}$@/fdlib/test/middleware/test_rpc.cpp) runs as `rpc_tests` against the dispatcher and nanopb. It checks registry validation, ID classification, exact reply bytes, callback counts and reuse of working storage. Short requests, unknown methods and malformed arguments must skip the callback. Handler and encode failures must return correlated errors. Retrying after an encode failure invokes the callback again.

The discovery case uses generated method traits and `FDRPC_DEF` with test handlers. It checks that an invalid stream is reported inside a normal result while a malformed argument produces an RPC error. The [DAQ discovery cases](@${fdBase}$@/fdlib/test/middleware/test_daq.cpp) cover the receiving side with simulated replies. The [ABF vector](../../../fdlib/test/middleware/test_abf.c) checks framing with service 120.

The [binding check](../../../tools/check-generated.sh) compares shared generated outputs. For service changes, also regenerate the registry, build the affected peers and verify the actual handlers and their side effects.

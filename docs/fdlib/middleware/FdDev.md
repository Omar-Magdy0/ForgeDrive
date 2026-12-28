# FdDev device identification

Import [FdDev.proto](@${fdBase}$@/fdlib/middleware/FdDev/FdDev.proto) into the application RPC schema. The generated registry includes `fddev.v1.FdDev.GetDeviceInfo` at ID 8032. Send `Fdrpc.Empty` over ABF service 120. Request 1 is `60 1f 01 00` before ABF framing.

## Initialization

Link [FdDev.cpp](@${fdBase}$@/fdlib/middleware/FdDev/FdDev.cpp) and the generated nanopb C binding. Call [FdDev::Init](@${fdBase}$@/fdlib/middleware/FdDev/FdDev.h) once before dispatch starts. Pass an application-owned `static constexpr DeviceInfo` with `uid` set to zero. FdDev borrows its address. Keep it immutable and alive until all dispatches finish. The API rejects temporaries. Each handler copies the metadata directly into its response and reads the current UID through [FdDrv_GetUid](../driver/Drv.md#device-uid). Each string holds up to 15 UTF-8 bytes plus a terminator. Supply complete, null-terminated strings within that limit.

| Field | Tag | Meaning |
|---|---:|---|
| `uid` | 1 | Fixed64 instance identifier read from the driver on each request. Zero indicates unavailable identity. |
| `schemaFingerprint` | 2 | uint32 identifying the application contract within the product. |
| `hardwareRevision` | 3 | Application-defined uint32 hardware revision. |
| `product` | 4 | Product or device family. |
| `firmwareVersion` | 5 | Informational installed version. Use the schema fingerprint for RPC lookup. |
| `target` | 6 | Firmware build target. |

The maximum encoded body is 72 bytes. The fixed64 takes 9 bytes, the two uint32 fields take up to 12 bytes together and three strings take up to 51 bytes. The 4-byte RPC header brings the maximum to 76 of 254 ABF payload bytes.

## Schema lookup

Use the application namespace's generated `SchemaFingerprint` constant. ForgeDriveMC advertises product `Fdmc` and the generated `Fdmc::SchemaFingerprint`. The FdRPC plugin computes CRC-32 over the serialized root-first descriptor graph, visiting each dependency once in import order. It clears the root filename, source locations and implicit JSON names to match the host registry. Method options and imported definitions contribute to the identity. The compact value can collide and provides no authentication.

Load the standalone `FdDev.desc` from the generated middleware directory through the [host registry](../../ForgeTool/FdrpcTool.md#runtime-schema-loading). The reply identifies the application schema. Resolve the product and value against local schemas. ForgeTool checks product-named descriptor and source files against the advertised CRC. Unknown and ambiguous fingerprints raise errors. The registry retains the full graph for deduplication.

## Verification

The RPC host suite exercises maximum-size dispatch and decoding. The [lookup fixture](../../ForgeTool/Verification.md) checks standalone loading, method mapping, deduplication and collision handling.

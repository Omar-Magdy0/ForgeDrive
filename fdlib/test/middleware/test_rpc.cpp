#include "TestRpc.rpc.h"
#include "Rpc.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <initializer_list>

FDRPC_DEF(Lookup, GetCount, (void)arg; ret.count = 2; return Rpc::DispatchSts_Ok;)
FDRPC_DEF(Lookup, GetItem, {
  ret          = {};
  ret.error    = arg.value == 0 ? LookupOk : LookupMissing;
  ret.has_item = ret.error == LookupOk;
  ret.item.count = 42;
  return Rpc::DispatchSts_Ok;
})
namespace {
using namespace Rpc;
using Byte = unsigned char;

struct Calls {
  unsigned count;
  uint16_t id;
  uint16_t rid;
};
Calls calls;
DispatchSts Increment(DispatchStack stack) {
  calls           = {calls.count + 1, stack.id, stack.rid};
  const auto& arg = *reinterpret_cast<const LookupKey*>(stack.arg.data());
  auto&       ret = *reinterpret_cast<LookupCount*>(stack.ret.data());
  ret.count = arg.value + 1;
  return DispatchSts_Ok;
}
DispatchSts Reject(DispatchStack stack) {
  calls = {calls.count + 1, stack.id, stack.rid};
  return DispatchSts_ExecErr;
}
const Method methods[] = {
    {1, &LookupKey_msg, &LookupCount_msg, Increment},
    {0x1234, &LookupKey_msg, &LookupCount_msg, Increment},
    {0x1fff, &LookupKey_msg, &LookupCount_msg, Reject},
};
struct Service {
  RpcServer<> server{methods};
  LookupKey   arg{};
  LookupCount ret{};
  Byte        reply[16]{};
  size_t      written = 99;
  Service() { calls = {}; }
  DispatchSts Dispatch(etl::span<Byte> request, size_t capacity = 16) {
    DispatchStack stack{0, 0, {reinterpret_cast<Byte*>(&arg), sizeof arg}, {reinterpret_cast<Byte*>(&ret), sizeof ret}};
    std::fill_n(reply, sizeof reply, 0xaa);
    auto status = server.Dispatch(request, {reply, capacity}, stack, written);
    REQUIRE(written <= capacity);
    for (size_t i = capacity; i < sizeof reply; ++i) REQUIRE(reply[i] == 0xaa);
    return status;
  }
  void CheckReply(std::initializer_list<Byte> expected) const {
    REQUIRE(written == expected.size());
    REQUIRE(std::equal(expected.begin(), expected.end(), reply));
  }
};
TEST_CASE("RPC validates method order, uniqueness and required pointers", "[rpc]") {
  REQUIRE(RpcServer<>(methods).validate() == DispatchSts_Ok);
  const Method reversed[]  = {methods[1], methods[0]};
  const Method duplicate[] = {methods[0], methods[0]};
  REQUIRE(RpcServer<>(reversed).validate() == DispatchSts_RegistryInvalid);
  REQUIRE(RpcServer<>(duplicate).validate() == DispatchSts_RegistryInvalid);
  const Method missing[] = {
      {2, nullptr, &LookupCount_msg, Increment},
      {2, &LookupKey_msg, nullptr, Increment},
      {2, &LookupKey_msg, &LookupCount_msg, nullptr},
  };
  for (auto& entry : missing) {
    const Method registry[] = {methods[0], entry};
    REQUIRE(RpcServer<>(registry).validate() == DispatchSts_RegistryInvalid);
  }
}
TEST_CASE_METHOD(Service, "RPC decodes a varint and echoes both little-endian IDs", "[rpc]") {
  Byte request[] = {0x34, 0x12, 0xcd, 0xab, 0x08, 0xac, 0x02}; // 300
  REQUIRE(Dispatch(request, 7) == DispatchSts_Ok);
  CheckReply({0x34, 0x12, 0xcd, 0xab, 0x08, 0xad, 0x02});
  REQUIRE(calls.count == 1);
  REQUIRE(calls.id == 0x1234);
  REQUIRE(calls.rid == 0xabcd);
  REQUIRE(arg.value == 300);
  // An omitted proto3 scalar must decode to zero even when reusing the previous object.
  Byte next[] = {1, 0, 0, 0};
  REQUIRE(Dispatch(next) == DispatchSts_Ok);
  CheckReply({1, 0, 0, 0, 8, 1});
  REQUIRE(calls.count == 2);
}
TEST_CASE("RPC discovery distinguishes service errors from dispatch errors", "[rpc]") {
  RpcServer<> server(TestRpc::registry);
  REQUIRE(server.validate() == DispatchSts_Ok);
  static_assert(TestRpc::MaxArgEncodeSz == LookupKey_size);
  static_assert(TestRpc::MaxRetEncodeSz == LookupResult_size);
  REQUIRE(TestRpc::registry[0].id == Lookup::Id_GetCount);
  REQUIRE(TestRpc::registry[1].id == Lookup::Id_GetItem);
  alignas(max_align_t) Byte arg[TestRpc::MaxArgStructSz];
  alignas(max_align_t) Byte ret[TestRpc::MaxRetStructSz];
  DispatchStack stack{0, 0, arg, ret};
  Byte          reply[4 + TestRpc::MaxRetEncodeSz]{};
  size_t        written = 0;
  // Empty GetCount argument followed by a GetItem with an out-of-range ID.
  Byte discover[] = {0x40, 0x1f, 0xff, 0xff};
  REQUIRE(server.Dispatch(discover, reply, stack, written) == DispatchSts_Ok);
  const Byte count[] = {0x40, 0x1f, 0xff, 0xff, 8, 2};
  REQUIRE(written == sizeof count);
  REQUIRE(std::equal(count, count + sizeof count, reply));
  Byte item[] = {0x41, 0x1f, 0, 0, 8, 0x80, 2};
  REQUIRE(server.Dispatch(item, reply, stack, written) == DispatchSts_Ok);
  const Byte invalid[] = {0x41, 0x1f, 0, 0, 8, 1};
  REQUIRE(written == sizeof invalid);
  REQUIRE(std::equal(invalid, invalid + sizeof invalid, reply));
  REQUIRE(idRpcType(reply[0] | (reply[1] << 8)) == RpcType_Call);
  Byte valid[] = {0x41, 0x1f, 1, 0};
  REQUIRE(server.Dispatch(valid, reply, stack, written) == DispatchSts_Ok);
  REQUIRE(written > 4);
  REQUIRE(written <= sizeof reply);
  REQUIRE(std::equal(valid, valid + sizeof valid, reply));
  LookupResult result{};
  REQUIRE(server.Decode(&LookupResult_msg, {reply + 4, written - 4}, &result) == DispatchSts_Ok);
  REQUIRE(result.error == LookupOk);
  REQUIRE(result.has_item);
  REQUIRE(result.item.count == 42);
  item[6] = 0x80; // Truncated argument now fails before the service runs.
  REQUIRE(server.Dispatch(item, reply, stack, written) == DispatchSts_InvalidArg);
  const Byte error[] = {0, 0, 0x41, 0x1f, 0, 0, 1};
  REQUIRE(written == sizeof error);
  REQUIRE(std::equal(error, error + sizeof error, reply));
  REQUIRE(idRpcType(reply[0] | (reply[1] << 8)) == RpcType_Err);
}
TEST_CASE("RPC classifies method IDs at the high-bit boundaries", "[rpc]") {
  REQUIRE(idRpcType(0) == RpcType_Err);
  REQUIRE(idRpcType(1) == RpcType_Call);
  REQUIRE(idRpcType(0x1fff) == RpcType_Call);
  REQUIRE(idRpcType(0x2000) == RpcType_Notif);
  REQUIRE(idRpcType(0x4000) == RpcType_Async);
  REQUIRE(idRpcType(0x6000) == RpcType_Stream);
  REQUIRE(idRpcType(0x8000) == RpcType_Control);
  REQUIRE(idRpcType(0xa000) == RpcType_None);
  REQUIRE(idRpcType(0xffff) == RpcType_None);
}
TEST_CASE_METHOD(Service, "RPC short requests produce no callback or reply", "[rpc]") {
  Byte request[] = {1, 0, 7, 0};
  for (size_t length = 0; length < sizeof request; ++length) {
    CAPTURE(length);
    REQUIRE(Dispatch({request, length}) == DispatchSts_ExecErr);
    CheckReply({});
    REQUIRE(calls.count == 0);
  }
}
TEST_CASE_METHOD(Service, "RPC lookup rejects missing IDs without invoking a neighbor", "[rpc]") {
  for (uint16_t id : {0, 2, 0x1233, 0x1235, 0xffff}) {
    CAPTURE(id);
    Byte request[] = {Byte(id), Byte(id >> 8), 0xfe, 0xca};
    REQUIRE(Dispatch(request, 7) == DispatchSts_NotFound);
    CheckReply({0, 0, Byte(id), Byte(id >> 8), 0xfe, 0xca, 2});
    REQUIRE(calls.count == 0);
  }
}
TEST_CASE_METHOD(Service, "RPC malformed arguments skip the handler and allow the next call", "[rpc]") {
  Byte request[] = {0x34, 0x12, 7, 0, 8, 0x80}; // Truncated varint.
  REQUIRE(Dispatch(request) == DispatchSts_InvalidArg);
  CheckReply({0, 0, 0x34, 0x12, 7, 0, 1});
  REQUIRE(calls.count == 0);
  request[5] = 42;
  REQUIRE(Dispatch(request) == DispatchSts_Ok);
  CheckReply({0x34, 0x12, 7, 0, 8, 43});
  REQUIRE(calls.count == 1);
}
TEST_CASE_METHOD(Service, "RPC handler failure replaces the normal result with an error", "[rpc]") {
  Byte request[] = {0xff, 0x1f, 9, 1};
  REQUIRE(Dispatch(request) == DispatchSts_ExecErr);
  CheckReply({0, 0, 0xff, 0x1f, 9, 1, 3});
  REQUIRE(calls.count == 1);
}
TEST_CASE_METHOD(Service, "RPC encode failure preserves callback effects and retries run again", "[rpc]") {
  Byte request[] = {1, 0, 9, 0, 8, 0xff, 0x7f}; // 16383 increments to a three-byte varint.
  REQUIRE(Dispatch(request, 7) == DispatchSts_InternalErr);
  CheckReply({0, 0, 1, 0, 9, 0, 4});
  REQUIRE(calls.count == 1);
  REQUIRE(ret.count == 16384);
  REQUIRE(Dispatch(request, 8) == DispatchSts_Ok);
  CheckReply({1, 0, 9, 0, 8, 0x80, 0x80, 1});
  REQUIRE(calls.count == 2);
}
TEST_CASE_METHOD(Service, "RPC handles maximum scalar payloads and truncated bodies", "[rpc]") {
  LookupKey key{UINT32_MAX};
  Byte body[LookupKey_size]{};
  size_t size = 0;
  REQUIRE(server.Encode(&LookupKey_msg, &key, body, size) == DispatchSts_Ok);
  REQUIRE(size == sizeof body);
  LookupKey decoded{};
  REQUIRE(server.Decode(&LookupKey_msg, body, &decoded) == DispatchSts_Ok);
  REQUIRE(decoded.value == UINT32_MAX);
  REQUIRE(server.Decode(&LookupKey_msg, {body, size - 1}, &decoded) == DispatchSts_InvalidArg);
  REQUIRE(server.Encode(&LookupKey_msg, &key, {body, sizeof body - 1}, size) == DispatchSts_InternalErr);
}

TEST_CASE_METHOD(Service, "RPC suppresses incomplete error replies", "[rpc]") {
  Byte request[] = {2, 0, 1, 0};
  for (size_t capacity = 0; capacity < 7; ++capacity) {
    CAPTURE(capacity);
    REQUIRE(Dispatch(request, capacity) == DispatchSts_InternalErr);
    CheckReply({});
    REQUIRE(calls.count == 0);
  }
}
} // namespace

#include "FdDev/FdDev.h"
#include <cstdlib>
#include "FdDev.rpc.h"
TEST_CASE("FdDev bootstrap returns bounded metadata at maximum wire size") {
  static_assert(FdDev::Id_GetDeviceInfo == 8032 && DeviceInfo_size == 72);
  static_assert(sizeof(DeviceInfo::product) == 16 && sizeof(DeviceInfo::firmwareVersion) == 16 && sizeof(DeviceInfo::target) == 16);
  static constexpr DeviceInfo info{0, UINT32_MAX, UINT32_MAX, "123456789012345", "abcdefghijklmno", "ABCDEFGHIJKLMNO"};
  FdDev::Init(info);
  RpcServer<> server(FdDev::registry);
  REQUIRE(server.validate() == DispatchSts_Ok);
  Byte request[]{0x60, 0x1f, 1, 0};
  Byte reply[4 + DeviceInfo_size]{};
  Empty arg{};
  DeviceInfo ret{};
  DispatchStack stack{0, 0, {reinterpret_cast<Byte*>(&arg), sizeof arg}, {reinterpret_cast<Byte*>(&ret), sizeof ret}};
  size_t written = 0;
  REQUIRE(setenv("FDDRV_UID", "0xffffffffffffffff", 1) == 0);
  REQUIRE(server.Dispatch(request, reply, stack, written) == DispatchSts_Ok);
  REQUIRE(written == sizeof reply);
  DeviceInfo decoded{};
  auto stream = pb_istream_from_buffer(reply + 4, written - 4);
  REQUIRE(pb_decode(&stream, &DeviceInfo_msg, &decoded));
  REQUIRE(decoded.uid == UINT64_MAX);
  REQUIRE(setenv("FDDRV_UID", "42", 1) == 0);
  REQUIRE(server.Dispatch(request, reply, stack, written) == DispatchSts_Ok);
  REQUIRE(ret.uid == 42);
  REQUIRE(unsetenv("FDDRV_UID") == 0);
  REQUIRE(decoded.schemaFingerprint == info.schemaFingerprint);
  REQUIRE(decoded.hardwareRevision == info.hardwareRevision);
  REQUIRE(std::string_view(decoded.product) == info.product);
  REQUIRE(std::string_view(decoded.firmwareVersion) == info.firmwareVersion);
  REQUIRE(std::string_view(decoded.target) == info.target);
}
TEST_CASE("FdDev exposes crash diagnostics and clearing") {
  static_assert(CrashFieldRequest_size == 3);
  static_assert(CrashFieldValue_size == 9);
  static_assert(sizeof(CrashFieldRequest) == 4);
  static_assert(sizeof(CrashFieldValue) == 16);
  static constexpr DeviceInfo info{};
  FdDev::Init(info);
  RpcServer<> server(FdDev::registry);
  REQUIRE(server.validate() == DispatchSts_Ok);
  Byte clearRequest[]{0x62, 0x1f, 1, 0};
  Byte reply[4 + CrashFieldValue_size]{};
  CrashFieldRequest arg{CrashField_CommonStatus};
  CrashFieldValue ret{};
  DispatchStack stack{0, 0, {reinterpret_cast<Byte*>(&arg), sizeof arg}, {reinterpret_cast<Byte*>(&ret), sizeof ret}};
  size_t written = 0;
  Byte statusRequest[]{0x61, 0x1f, 1, 0, 0x08, 0xe8, 0x07};
  REQUIRE(server.Dispatch(statusRequest, reply, stack, written) == DispatchSts_Ok);
  CrashFieldValue decoded{};
  auto stream = pb_istream_from_buffer(reply + 4, written - 4);
  REQUIRE(pb_decode(&stream, &CrashFieldValue_msg, &decoded));
  REQUIRE(decoded.which_value == CrashFieldValue_u32_tag);
  REQUIRE(decoded.value.u32 == CrashStatus_Unavailable);
  Byte armRequest[]{0x61, 0x1f, 1, 0, 0x08, 0xd0, 0x0f};
  REQUIRE(server.Dispatch(armRequest, reply, stack, written) == DispatchSts_Ok);
  REQUIRE(written == 4);
  CrashFieldValue zero{};
  zero.which_value = CrashFieldValue_u32_tag;
  zero.value.u32 = 0;
  Byte encoded[4 + CrashFieldValue_size]{};
  pb_ostream_t encodedStream = pb_ostream_from_buffer(encoded + 4, sizeof encoded - 4);
  REQUIRE(pb_encode(&encodedStream, &CrashFieldValue_msg, &zero));
  REQUIRE(encodedStream.bytes_written == 5);
  REQUIRE(server.Dispatch(clearRequest, reply, stack, written) == DispatchSts_Ok);
  REQUIRE(written == 4);
}

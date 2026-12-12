#pragma once
#include "RpcDef.h"
#include <etl/span.h>
#include <pb.h>
#include <pb_decode.h>
#include <pb_encode.h>
#include <stdint.h>
#define FDRPC_DEF(m, op)                                   \
  Rpc::DispatchSts Fdmc::m(Rpc::DispatchStack stack) {     \
    using Arg = MethodTraits<Fdmc::Id::Id_##m>::Arg;       \
    using Ret = MethodTraits<Fdmc::Id::Id_##m>::Ret;       \
    Arg& arg  = *reinterpret_cast<Arg*>(stack.arg.data()); \
    Ret& ret  = *reinterpret_cast<Ret*>(stack.ret.data()); \
    op                                                     \
  }
namespace Rpc {
template <typename... Ts> constexpr auto Max(Ts... values) {
  using T  = std::common_type_t<Ts...>;
  T result = 0;
  ((result = T(values) > result ? T(values) : result), ...);
  return result;
}
struct DispatchStack {
  uint16_t                 id;
  uint16_t                 rid;
  etl::span<unsigned char> arg;
  etl::span<unsigned char> ret;
};
struct Method {
  const uint16_t      id;
  const pb_msgdesc_t* arg;
  const pb_msgdesc_t* ret;
  DispatchSts (*cb)(DispatchStack stack);
};
class BinarySearch {
public:
  template <typename T> static T* find(etl::span<T> registry, uint16_t id) {
    size_t L = 0;
    size_t R = registry.size();
    while (L != R) {
      auto m = L + (R - L) / 2;
      if (registry[m].id < id) L = m + 1;
      else R = m;
    }
    return (L < registry.size() && registry[L].id == id) ? &registry[L] : nullptr;
  }
};
template <typename SearchPolicy = BinarySearch> class RpcServer {
private:
  etl::span<const Method> registry;
public:
  RpcServer(etl::span<const Method> _registry) : registry(_registry) {}
  DispatchSts validate() {
    // Validate registry (no null methods, ordered ascending, etc)
    for (size_t i = 0; i < registry.size(); i++) {
      const bool badOrder = (i > 0) && (registry[i].id <= registry[i - 1].id);
      if (!registry[i].cb || !registry[i].ret || !registry[i].arg || badOrder) return DispatchSts_RegistryInvalid;
    }
    return DispatchSts_Ok;
  }
  DispatchSts Dispatch(etl::span<unsigned char> rx, etl::span<unsigned char> tx, DispatchStack stack, size_t& written) {
    written         = 0;
    uint16_t&   id  = stack.id;
    uint16_t&   rid = stack.rid;
    DispatchSts sts;
    if (rx.size() < 4) return DispatchSts_ExecErr;
    id                   = static_cast<uint16_t>(rx[0]) | static_cast<uint16_t>(rx[1] << 8);
    rid                  = static_cast<uint16_t>(rx[2]) | static_cast<uint16_t>(rx[3] << 8);
    const Method* method = SearchPolicy::find(registry, id);
    if (!method) sts = DispatchSts_NotFound;
    else {
      sts = Decode(method->arg, rx.subspan(4), stack.arg.data());
      if (sts == DispatchSts_Ok) sts = method->cb(stack);
      if (sts == DispatchSts_Ok) {
        tx[0]         = static_cast<unsigned char>(id);
        tx[1]         = static_cast<unsigned char>(id >> 8);
        tx[2]         = static_cast<unsigned char>(rid);
        tx[3]         = static_cast<unsigned char>(rid >> 8);
        size_t ret_sz = 0;
        sts           = Encode(method->ret, stack.ret.data(), tx.subspan(4), ret_sz);
        written       = 4 + ret_sz;
      }
    }
    if (sts != DispatchSts_Ok) sts = Err(id, rid, sts, tx, written);
    return sts;
  };
  DispatchSts Encode(const pb_msgdesc_t* desc, const void* src, etl::span<unsigned char> output, size_t& written) {
    pb_ostream_t stream = pb_ostream_from_buffer(output.data(), output.size());
    bool         Sts    = pb_encode(&stream, desc, src);
    written             = stream.bytes_written;
    return Sts ? DispatchSts_Ok : DispatchSts_InternalErr;
  }
  DispatchSts Decode(const pb_msgdesc_t* desc, etl::span<const unsigned char> input, void* dst) {
    pb_istream_t stream = pb_istream_from_buffer(input.data(), input.size());
    bool         Sts    = pb_decode(&stream, desc, dst);
    return Sts ? DispatchSts_Ok : DispatchSts_InvalidArg;
  }
  DispatchSts Err(uint16_t id, uint16_t rid, DispatchSts err, etl::span<unsigned char> buf, size_t& written) {
    constexpr size_t headerSz = sizeof(uint16_t) * 3 + sizeof(unsigned char);
    if (buf.size() < headerSz) return DispatchSts_InternalErr;
    buf[0]  = 0;
    buf[1]  = 0;
    buf[2]  = static_cast<unsigned char>(id);
    buf[3]  = static_cast<unsigned char>(id >> 8);
    buf[4]  = static_cast<unsigned char>(rid);
    buf[5]  = static_cast<unsigned char>(rid >> 8);
    buf[6]  = static_cast<unsigned char>(err);
    written = headerSz;
    return err;
  }
};
}; // namespace Rpc

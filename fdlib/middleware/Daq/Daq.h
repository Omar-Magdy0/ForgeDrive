#pragma once
#include "Atomic.h"
#include "Daq.npb.h"
#include "Ring.h"
#include "etl/tuple.h"
#include <stddef.h>
#include <stdint.h>
#define DAQ_RPCDEF(m, op) FDRPC_DEF(Daq, m, op)
namespace Daq {
using PackedId                    = uint_fast8_t;
using ChannelInfo                 = ::DaqChannel;
constexpr PackedId DaqIdMask      = 0xFFu;
constexpr PackedId DaqStreamMask  = 0x0Fu;
constexpr PackedId DaqChannelMask = 0x0Fu;
constexpr size_t   DaqMaxStreams  = 16;
constexpr size_t   DaqMaxChannels = 16;
// Accept the nanopb ID width so validation can happen before narrowing.
constexpr bool DaqIsValidId(uint32_t id) { return id <= DaqIdMask; }
// Precondition: stream and channel are both in [0, 15].
constexpr PackedId DaqMakeId(PackedId stream, PackedId channel) { return static_cast<PackedId>((stream << 4) | channel); }
constexpr PackedId DaqGetStreamId(PackedId id) { return (id >> 4) & DaqStreamMask; }
constexpr PackedId DaqGetChannelId(PackedId id) { return id & DaqChannelMask; }
struct StreamInfo {
  DaqStream          desc;
  const ChannelInfo* channels;
  template <size_t N> constexpr StreamInfo(const DaqStream& info, const ChannelInfo (&channels)[N]) : desc(info), channels(channels) {
    static_assert(N > 0 && N <= DaqMaxChannels);
    desc.channelCount = N;
  }
};
template <DaqFormat F> struct FormatType;
template <> struct FormatType<DaqFormat_Int16> {
  using type = int16_t;
};
template <> struct FormatType<DaqFormat_Uint16> {
  using type = uint16_t;
};
template <> struct FormatType<DaqFormat_Int32> {
  using type = int32_t;
};
template <> struct FormatType<DaqFormat_Uint32> {
  using type = uint32_t;
};
template <> struct FormatType<DaqFormat_Float32> {
  using type = float;
};
template <DaqFormat F> using FormatType_t = typename FormatType<F>::type;
template <const auto& Streams, size_t S> struct StreamTraits {
  static_assert(S < std::size(Streams));
  static constexpr size_t N = Streams[S].desc.channelCount;
private:
  template <size_t... I> static auto MakeSample(std::index_sequence<I...>) -> etl::tuple<FormatType_t<Streams[S].channels[I].format>...>;
public:
  using Sample = decltype(MakeSample(std::make_index_sequence<N>{}));
};
template <typename Tuple, size_t Capacity> struct StreamStorage;
template <size_t Capacity, typename... Ts> struct StreamStorage<etl::tuple<Ts...>, Capacity> {
  using type = etl::tuple<etl::array<Ts, Capacity>...>;
};
struct StreamCodecBase {};
template <const auto& Streams, size_t Sidx, size_t bufLen> struct StreamCodec : StreamCodecBase {
  using Traits              = StreamTraits<Streams, Sidx>;
  using Sample              = typename Traits::Sample;
  using Storage             = typename StreamStorage<Sample, bufLen>::type;
  static constexpr size_t N = Traits::N;
  Storage                 buff;
  Fd::Atomic<size_t>      head{0};
  Fd::Atomic<size_t>      tail{0};
  static constexpr size_t Next(size_t idx) {
    ++idx;
    return idx == bufLen ? 0 : idx;
  }
  template <size_t... I> void WriteSample(size_t idx, const Sample& sample, std::index_sequence<I...>) {
    ((etl::get<I>(buff)[idx] = etl::get<I>(sample)), ...);
  }
  bool Push(const Sample& sample) {
    const auto h    = head.load(std::memory_order_relaxed);
    const auto next = Next(h);
    if (next == tail.load(std::memory_order_acquire)) return false;
    WriteSample(h, sample, std::make_index_sequence<N>{});
    head.store(next, std::memory_order_release);
    return true;
  }
  size_t Size() const {
    const auto t = tail.load(std::memory_order_relaxed);
    const auto h = head.load(std::memory_order_acquire);
    return h >= t ? h - t : bufLen - t + h;
  }
  template <size_t Ch> const auto& Channel() const { return etl::get<Ch>(buff); }
  void                             Reserve(size_t& i1, size_t& c1, size_t& i2, size_t& c2) const {
    const auto t = tail.load(std::memory_order_relaxed);
    const auto h = head.load(std::memory_order_acquire);
    i1           = t;
    i2           = 0;
    if (h >= t) {
      c1 = h - t;
      c2 = 0;
    } else {
      c1 = bufLen - t;
      c2 = h;
    }
  }
  void Commit(size_t count) {
    auto t  = tail.load(std::memory_order_relaxed);
    t      += count;
    if (t >= bufLen) t -= bufLen;
    tail.store(t, std::memory_order_release);
  }
};
} // namespace Daq

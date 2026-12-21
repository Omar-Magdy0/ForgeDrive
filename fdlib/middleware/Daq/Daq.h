#pragma once
#include "Atomic.h"
#include "DaqTypes.h"
#include "etl/array.h"
#include "etl/tuple.h"
#include "etl/vector.h"
#include <iterator>
#include <limits>
#include <stddef.h>
#include <stdint.h>
#include <type_traits>
#include <utility>
#define DAQ_RPCDEF(m, op) FDRPC_DEF(Daq, m, op)
namespace Daq {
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
using Payload = etl::vector_ext<unsigned char>;
enum class CodecEvent : uint_fast8_t { None, FullFrame, Error };
struct CodecConfig {
  size_t   samplesPerBlock = 32;
  size_t   blocksPerSync   = 64;
  uint32_t maxLatency_ms   = 2;
};
struct BatchState {
  size_t   i1 = 0, c1 = 0, i2 = 0, c2 = 0;
  size_t   count = 0, nextChannel = 0;
  uint32_t firstCounter = 0;
};
struct StreamCodecBase {
  explicit StreamCodecBase(CodecConfig config = {}) : config(config) {}
  size_t Dropped() const;
  // Consumer only. Takes effect at the next batch boundary.
  void ForceSync();
protected:
  const CodecConfig config;
  BatchState        batch;
  uint32_t          sampleRate   = 0;
  uint32_t          lastCounter  = 0; // Published with head under AtomicGuard.
  uint32_t          producerNext = 0;
  bool              draining     = false;
  bool              reseed       = true;
  bool              Accept(bool full, bool empty, uint32_t counter);
  size_t            Target(size_t capacity, size_t usable, size_t width) const;
  enum class BatchAction { Wait, Sync, Samples, Error };
  BatchAction BeginBatch(BatchState& snapshot, uint32_t now, size_t target, size_t capacity, size_t syncSize);
  void        SyncBlock(Payload& out, PackedId address, const StreamInfo& stream, const PredictorState* states);
  void        SampleBlock(Payload& out, PackedId address, const void* data, const ChannelInfo& channel, PredictorState& state);
  void        FinishBatch();
private:
  Fd::Atomic<size_t> dropped{0};
  size_t             blocks   = 0;
  uint32_t           expected = 0, pendingSince = 0;
  uint8_t            sequence = 0;
  bool               forced = false, waiting = false;
  void               Header(Payload& out, PackedId address, uint8_t control);
};
template <const auto& Streams, size_t Sidx, size_t bufLen> struct StreamCodec : StreamCodecBase {
  using StreamCodecBase::StreamCodecBase;
  using Traits              = StreamTraits<Streams, Sidx>;
  using Sample              = typename Traits::Sample;
  using Storage             = typename StreamStorage<Sample, bufLen>::type;
  static constexpr size_t N = Traits::N;
  static_assert(bufLen >= 2 && std::size(Streams) <= DaqMaxStreams);
  // Both contexts must be quiescent and the old run drained.
  bool SetSampleRate(uint32_t hz);
  // Implicit ticks continue from the last attempted tick, even after rejection.
  bool Push(const Sample& sample) { return Push(sample, producerNext); }
  bool Push(const Sample& sample, uint32_t counter);
  // Retain a FullFrame until accepted by the transport. Do not manually
  // Commit while Process owns a batch.
  CodecEvent Process(uint32_t now_ms, Payload& out);
  size_t     Size() const {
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
private:
  static constexpr auto&  stream = Streams[Sidx];
  static constexpr size_t Widest();
  static constexpr size_t SyncSize();
  static_assert(SyncSize() && SyncSize() <= MaxPayload, "Unsupported DAQ format or compression");
  Storage                       buff;
  etl::array<PredictorState, N> predictor{};
  Fd::Atomic<size_t>            head{0}, tail{0};
  template <size_t... I> void   Seed(std::index_sequence<I...>);
  template <size_t... I> void   Encode(Payload& out, std::index_sequence<I...>);
  static constexpr size_t       Next(size_t idx) {
    ++idx;
    return idx == bufLen ? 0 : idx;
  }
  template <size_t... I> void WriteSample(size_t idx, const Sample& sample, std::index_sequence<I...>) {
    ((etl::get<I>(buff)[idx] = etl::get<I>(sample)), ...);
  }
};
} // namespace Daq
#include "Daq.tpp"

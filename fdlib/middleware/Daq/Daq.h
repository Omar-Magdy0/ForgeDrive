#pragma once
#include "Atomic.h"
#include "Daq.npb.h"
#include "Ring.h"
#include "etl/array.h"
#include "etl/vector.h"
#include <cstddef>
#include <cstdint>
#include <stddef.h>
#include <stdint.h>
#define DAQ_DEF(m, op) FDRPC_DEF(Daq, m, op)
namespace Daq {
struct DaqEntry {
  uint16_t    id;
  const void* desc;
};
constexpr bool     DaqIsValidId(uint16_t id) { return (id >> 8) != 0; }
constexpr uint16_t DaqNullId = 0;
constexpr uint16_t DaqMakeId(uint16_t stream, uint16_t channel) {
  return (stream == 0 || stream > 0xFFu || channel > 0xFFu) ? DaqNullId : ((stream << 8) | channel);
}
constexpr uint16_t                 DaqGetStreamId(uint16_t id) { return id >> 8; }
constexpr uint16_t                 DaqGetChannelId(uint16_t id) { return id & 0xFFu; }
constexpr bool                     DaqIsStreamId(uint16_t id) { return DaqGetStreamId(id) != 0; }
constexpr bool                     DaqIsChannelId(uint16_t id) { return DaqGetStreamId(id) != 0 && DaqGetChannelId(id) != 0; }
template <size_t N> constexpr bool DaqValidateRegistry(const DaqEntry (&entries)[N]) {
  for (size_t i = 0; i < N; ++i) {
    if (!DaqIsValidId(entries[i].id)) return false;
    if (entries[i].desc == nullptr) return false;
    if (i > 0 && entries[i].id <= entries[i - 1].id) return false;
  }
  return true;
}
enum class CodecEvent {
  CodecEvent_None = 0,
  CodecEvent_Write,
};
enum class CodecState {
  CodecEvent_Idle = 0,
  CodecEvent_StreamHeader,
};
struct StreamCodecBase {
  uint32_t           lastProcess_ms = 0;
  size_t             minBatch       = 10;
  uint32_t           maxLatency_ms  = 2;
  uint32_t           lastCounter    = 0;
  bool               overflow       = false;
  Fd::Atomic<size_t> dropped{0};
  void               IncrementDropped();
  size_t             Dropped() const;
protected:
  bool ShouldProcessBatch(uint32_t time_ms, size_t count) const;
};
template <typename T, size_t N, size_t bufLen> struct StreamCodec : StreamCodecBase {
  using RegistryView = etl::span<const Daq::DaqEntry, N + 1>;
  using Sample       = etl::array<T, N>;
  const RegistryView           entries;
  Fd::RingFast<Sample, bufLen> buff;
  StreamCodec(const Daq::DaqEntry* entry) : entries(entry, N + 1) { Clear(); }
  bool Push(const Sample& sample, uint32_t counter) {
    if (overflow && !buff.Empty()) {
      IncrementDropped();
      return false;
    }
    overflow = false;
    if (!buff.Push(sample)) {
      overflow = true;
      IncrementDropped();
      return false;
    }
    lastCounter = counter;
    return true;
  }
  void Clear() {
    buff.Clear();
    dropped = 0;
  }
  CodecEvent Process(uint32_t time_ms, etl::vector_ext<unsigned char>& out) {
    size_t   count;
    uint32_t counter;
    {
      Fd::AtomicGuard guard;
      count   = buff.Size();
      counter = lastCounter;
    }
    if (!ShouldProcessBatch(time_ms, count)) return CodecEvent::CodecEvent_None;
    const uint32_t firstCounter = counter - uint32_t(count - 1);
    out.clear();
    out.uninitialized_resize(6);
    out[0]         = static_cast<unsigned char>(DaqGetStreamId(StreamId()));
    out[1]         = static_cast<unsigned char>(firstCounter);
    out[2]         = static_cast<unsigned char>(firstCounter >> 8);
    out[3]         = static_cast<unsigned char>(firstCounter >> 16);
    out[4]         = static_cast<unsigned char>(firstCounter >> 24);
    lastProcess_ms = time_ms;
    return CodecEvent::CodecEvent_None;
  }
  uint16_t StreamId() const { return entries[0].id; }
  uint16_t ChannelId(size_t ch) const { return entries[ch + 1].id; }
private:
};
} // namespace Daq

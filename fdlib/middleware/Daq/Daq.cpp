#include "Daq.h"
#include "Packing.h"
#include <algorithm>
#include <cstring>
namespace Daq {
namespace {
void Append(Payload& out, uint32_t value, size_t width) {
  for (size_t i = 0; i < width; ++i) {
    out.push_back(static_cast<unsigned char>(value));
    value >>= 8;
  }
}
// Read the object representation, including raw Float32, in native byte order.
struct Samples {
  const unsigned char* data;
  size_t               width;
  size_t               first, split, second;
  uint32_t             Read(size_t pos) const {
    const auto idx = pos < split ? first + pos : second + (pos - split);
    if (width == 2) {
      uint16_t x;
      std::memcpy(&x, data + idx * 2, 2);
      return x;
    }
    uint32_t x;
    std::memcpy(&x, data + idx * 4, 4);
    return x;
  }
};
uint32_t ZigZag(uint32_t residual, size_t width) {
  const uint32_t mask = width == 2 ? UINT16_MAX : UINT32_MAX;
  return ((residual << 1) ^ (0u - (residual >> (width * 8 - 1)))) & mask;
}
uint32_t Predict(uint32_t x, PredictorState& state, DaqComp mode, size_t width) {
  if (mode == DaqComp_Xor) {
    const auto bits = x ^ state.prev;
    state.prev      = x;
    return bits;
  }
  const uint32_t mask     = width == 2 ? UINT16_MAX : UINT32_MAX;
  const uint32_t delta    = (x - state.prev) & mask;
  const uint32_t residual = (delta - (mode == DaqComp_Dod ? state.prevDelta : 0u)) & mask;
  state                   = {x, delta};
  return ZigZag(residual, width);
}
// Probe the width first, then replay directly from the reservation.
bool PackFixed(Payload& out, const Samples& samples, size_t count, DaqComp mode, PredictorState& state) {
  auto     probe = state;
  uint32_t used  = 0;
  for (size_t i = 0; i < count; ++i) used |= Predict(samples.Read(i), probe, mode, samples.width);
  unsigned bits = 0;
  for (; used; used >>= 1) ++bits;
  if (1 + (bits * count + 7) / 8 >= count * samples.width) return false;
  out.push_back(bits);
  if (!bits) {
    state = probe;
    return true;
  }
  uint64_t word    = 0;
  unsigned pending = 0;
  for (size_t i = 0; i < count; ++i) {
    word    |= uint64_t(Predict(samples.Read(i), state, mode, samples.width)) << pending;
    pending += bits;
    while (pending >= 8) {
      out.push_back(static_cast<unsigned char>(word));
      word    >>= 8;
      pending  -= 8;
    }
  }
  if (pending) out.push_back(static_cast<unsigned char>(word));
  return true;
}
// Greedy selector probes leave the predictor unchanged on failure.
bool Pack(Payload& out, const Samples& samples, size_t count, const ChannelInfo& channel, PredictorState& state) {
  if (channel.packing == DaqPacking_BP) return PackFixed(out, samples, count, channel.comp, state);
  const auto   layout = Packing::Words(channel.packing);
  size_t       pos    = 0;
  const size_t rawEnd = out.size() + count * samples.width;
  while (pos < count) {
    if (out.size() + layout.bytes >= rawEnd) return false;
    unsigned s = 0;
    for (; s < layout.size; ++s) {
      const auto&  selector = layout.selectors[s];
      const size_t n        = std::min<size_t>(selector.slots, count - pos);
      auto         probe    = state;
      uint64_t     word     = uint64_t(s) << (layout.bytes * 8 - 4);
      unsigned     shift    = 0;
      size_t       i        = 0;
      for (; i < n; ++i) {
        const auto bits = selector.Bits(i);
        const auto z    = Predict(samples.Read(pos + i), probe, channel.comp, samples.width);
        if (bits < 32 && (z >> bits)) break;
        word  |= uint64_t(z) << shift;
        shift += bits;
      }
      if (i != n) continue;
      Append(out, uint32_t(word), 4);
      if (layout.bytes == 8) Append(out, uint32_t(word >> 32), 4);
      state  = probe;
      pos   += n;
      break;
    }
    if (s == layout.size) return false; // A 32-bit word has only 28 payload bits.
  }
  return true;
}
} // namespace
size_t StreamCodecBase::Dropped() const { return dropped.load(); }
void   StreamCodecBase::ForceSync() { forced = true; }
bool   StreamCodecBase::Accept(bool full, bool empty, uint32_t counter) {
  producerNext = counter + 1u;
  draining     = full || (!empty && (draining || counter != lastCounter + 1u));
  if (draining) dropped.store(dropped.load() + 1);
  return !draining;
}
size_t StreamCodecBase::Target(size_t capacity, size_t usable, size_t width) const {
  if (!sampleRate || capacity < 3 || config.samplesPerBlock > 64) return 0;
  return std::min(std::min(config.samplesPerBlock, usable), (std::min(capacity, MaxPayload) - 3) / width);
}
StreamCodecBase::BatchAction StreamCodecBase::BeginBatch(BatchState& snapshot, uint32_t now, size_t target, size_t capacity, size_t syncSize) {
  const size_t available = snapshot.c1 + snapshot.c2;
  if (!available) {
    waiting = false;
    return BatchAction::Wait;
  }
  // The guarded snapshot contains the newest counter. Derive the oldest
  // before clipping the reservation to the batch size.
  snapshot.firstCounter -= uint32_t(available - 1);
  const bool reset       = reseed || snapshot.firstCounter != expected;
  const bool sync        = reset || forced || (config.blocksPerSync && blocks >= config.blocksPerSync);
  if (sync && capacity < syncSize) return BatchAction::Error;
  if (available < target) {
    if (!waiting) pendingSince = now;
    waiting = true;
    if (now - pendingSince < config.maxLatency_ms) return BatchAction::Wait;
  }
  waiting        = false;
  snapshot.count = std::min(available, target);
  snapshot.c1    = std::min(snapshot.c1, snapshot.count);
  snapshot.c2    = snapshot.count - snapshot.c1;
  batch          = snapshot;
  reseed         = reset;
  return sync ? BatchAction::Sync : BatchAction::Samples;
}
void StreamCodecBase::Header(Payload& out, PackedId address, uint8_t control) {
  out.push_back(address);
  out.push_back(control);
  out.push_back(sequence++);
}
void StreamCodecBase::SyncBlock(Payload& out, PackedId address, const StreamInfo& stream, const PredictorState* states) {
  Header(out, address, 0x40);
  Append(out, batch.firstCounter, 4);
  Append(out, sampleRate, 4);
  for (size_t i = 0; i < stream.desc.channelCount; ++i) {
    const auto& ch = stream.channels[i];
    if (ch.comp == DaqComp_None) continue;
    const size_t width = Width(ch.format);
    Append(out, states[i].prev, width);
    if (ch.comp == DaqComp_Dod) Append(out, states[i].prevDelta, width);
  }
  blocks = 0;
  forced = reseed = false;
}
void StreamCodecBase::SampleBlock(Payload& out, PackedId address, const void* data, const ChannelInfo& channel, PredictorState& state) {
  const auto width = Width(channel.format);
  const auto mode  = channel.comp;
  Header(out, address, uint8_t(batch.count - 1));
  const Samples samples{static_cast<const unsigned char*>(data), width, batch.i1, batch.c1, batch.i2};
  const auto    start = out.size();
  auto          next  = state;
  if (mode == DaqComp_None || !Pack(out, samples, batch.count, channel, next)) {
    out.resize(start);
    next = state;
    for (size_t i = 0; i < batch.count; ++i) {
      const auto x = samples.Read(i);
      Append(out, x, width);
      if (mode != DaqComp_None) Predict(x, next, mode, width);
    }
  }
  state = next;
  if (blocks < config.blocksPerSync) ++blocks;
}
void StreamCodecBase::FinishBatch() {
  expected    = batch.firstCounter + uint32_t(batch.count);
  batch.count = 0;
}
} // namespace Daq

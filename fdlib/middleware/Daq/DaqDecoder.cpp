#include "DaqDecoder.h"
#include "Packing.h"
#include <cstring>
namespace Daq {
namespace {
uint32_t Read(const unsigned char* p, size_t width) {
  uint32_t x = p[0] | (uint32_t(p[1]) << 8);
  if (width == 4) x |= (uint32_t(p[2]) << 16) | (uint32_t(p[3]) << 24);
  return x;
}
bool Unpack(const unsigned char* p, size_t len, unsigned char* dst, size_t count, const ChannelInfo& channel, PredictorState& state) {
  const auto mode = channel.comp;
  if (mode == DaqComp_None || !len) return false;
  const auto     width = Width(channel.format);
  const uint32_t mask  = width == 2 ? UINT16_MAX : UINT32_MAX;
  auto           emit  = [&](uint32_t z) {
    if (mode == DaqComp_Xor) state.prev ^= z;
    else {
      uint32_t delta = (z >> 1) ^ (0u - (z & 1));
      if (mode == DaqComp_Dod) delta += state.prevDelta;
      state = {(state.prev + delta) & mask, delta & mask};
    }
    for (size_t j = 0; j < width; ++j) *dst++ = static_cast<unsigned char>(state.prev >> (8 * j));
  };
  if (channel.packing == DaqPacking_BP) {
    const unsigned bits = *p++;
    if (bits > width * 8 || len != 1 + (count * bits + 7) / 8) return false;
    const auto slotMask = (uint64_t(1) << bits) - 1;
    unsigned   pending  = 0;
    uint64_t   word     = 0;
    for (size_t i = 0; i < count; ++i) {
      while (pending < bits) {
        word    |= uint64_t(*p++) << pending;
        pending += 8;
      }
      emit(uint32_t(word & slotMask));
      pending  -= bits;
      word    >>= bits;
    }
    return word == 0;
  }
  const auto layout = Packing::Words(channel.packing);
  if (len % layout.bytes) return false;
  const unsigned payloadBits = layout.bytes * 8 - 4;
  for (; len; p += layout.bytes, len -= layout.bytes) {
    if (!count) return false;
    uint64_t word = Read(p, 4);
    if (layout.bytes == 8) word |= uint64_t(Read(p + 4, 4)) << 32;
    const auto s = word >> payloadBits;
    if (s >= layout.size) return false;
    const auto& selector  = layout.selectors[s];
    word                 &= (uint64_t(1) << payloadBits) - 1;
    for (unsigned i = 0; i < selector.slots && count; ++i, --count) {
      const auto bits = selector.Bits(i);
      const auto z    = word & ((uint64_t(1) << bits) - 1);
      if (z > mask) return false;
      emit(uint32_t(z));
      word >>= bits;
    }
    if (word) return false;
  }
  return count == 0;
}
} // namespace
bool StreamDecoder::Configure(size_t streamId, const ChannelInfo* desc, size_t size, unsigned char* buffer, size_t bytes) {
  *this = {};
  if (!desc || !buffer || streamId >= DaqMaxStreams || !size || size > DaqMaxChannels) return false;
  for (size_t i = 0; i < size; ++i) {
    const auto& c = desc[i];
    if (c.packing > DaqPacking_Simple16 || !Supports(c.format, c.comp)) return false;
    stride += Width(c.format);
    if (c.comp == DaqComp_None) continue;
    syncSize += Width(c.format) * (c.comp == DaqComp_Dod ? 2 : 1);
  }
  if (bytes < stride) return false;
  id       = streamId;
  n        = size;
  channels = desc;
  storage  = buffer;
  capacity = bytes;
  return true;
}
void StreamDecoder::Invalidate() {
  if (next) ++stats.incomplete;
  synced = false;
  next = published = 0;
}
void StreamDecoder::TransportLost() {
  ++stats.transportLosses;
  Invalidate();
}
DecodeEvent StreamDecoder::Invalid() {
  ++stats.malformed;
  Invalidate();
  return DecodeEvent::Invalid;
}
DecodeEvent StreamDecoder::Sync(const unsigned char* p, size_t len) {
  if (len != syncSize || DaqGetChannelId(p[0]) || !Read(p + 7, 4)) return Invalid();
  const auto first = Read(p + 3, 4);
  if (synced && p[2] != sequence) ++stats.sequenceGaps;
  if (anchored && first != counter) ++stats.counterGaps;
  Invalidate();
  counter   = first;
  rate      = Read(p + 7, 4);
  sequence  = p[2] + 1;
  p        += 11;
  for (size_t i = 0; i < n; ++i) {
    const auto& c = channels[i];
    if (c.comp == DaqComp_None) continue;
    const auto w  = Width(c.format);
    states[i]     = {Read(p, w), 0};
    p            += w;
    if (c.comp == DaqComp_Dod) {
      states[i].prevDelta  = Read(p, w);
      p                   += w;
    }
  }
  synced = anchored = true;
  return DecodeEvent::Sync;
}
size_t StreamDecoder::Offset(size_t channel) const {
  size_t offset = 0;
  for (size_t i = 0; i < channel; ++i) offset += Width(channels[i].format);
  return offset * count;
}
bool StreamDecoder::SampleBits(size_t channel, size_t index, uint32_t& value) const {
  if (channel >= n || index >= published) return false;
  const auto w = Width(channels[channel].format);
  value        = Read(storage + Offset(channel) + index * w, w);
  return true;
}
DecodeEvent StreamDecoder::Decode(const unsigned char* p, size_t len) {
  published = 0;
  if (!channels || !p || len < 3 || len > MaxPayload || DaqGetStreamId(p[0]) != id) return Invalid();
  if (p[1] == 0x40) return Sync(p, len);
  const auto ch = DaqGetChannelId(p[0]);
  if (ch >= n || p[1] >= 64 || len == 3) return Invalid();
  if (!synced) return DecodeEvent::Waiting;
  if (p[2] != sequence) {
    ++stats.sequenceGaps;
    Invalidate();
    return DecodeEvent::Gap;
  }
  if (ch != next || (ch && count != p[1] + 1)) return Invalid();
  count = p[1] + 1;
  if (stride * count > capacity) {
    Invalidate();
    return DecodeEvent::NoSpace;
  }
  p                 += 3;
  len               -= 3;
  const auto& c      = channels[ch];
  const auto  w      = Width(c.format);
  auto*       dst    = storage + Offset(ch);
  auto&       state  = states[ch];
  if (len == count * w) {
    std::memcpy(dst, p, len);
    // The final two raw values fully determine both predictor fields.
    if (c.comp == DaqComp_Xor) state.prev = Read(p + len - w, w);
    else if (c.comp != DaqComp_None) {
      const auto last = Read(p + len - w, w);
      const auto prev = count == 1 ? state.prev : Read(p + len - 2 * w, w);
      state           = {last, (last - prev) & (w == 2 ? UINT16_MAX : UINT32_MAX)};
    }
  } else if (len > count * w || !Unpack(p, len, dst, count, c, state)) return Invalid();
  ++sequence;
  if (++next < n) return DecodeEvent::Partial;
  next       = 0;
  counter   += count;
  published  = count;
  ++stats.batches;
  return DecodeEvent::Complete;
}
} // namespace Daq

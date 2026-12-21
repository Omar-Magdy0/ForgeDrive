#pragma once
#include "Daq.npb.h"
#include <stddef.h>
#include <stdint.h>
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
constexpr size_t MaxPayload = 254;
constexpr size_t Width(DaqFormat f) { return f == DaqFormat_Int16 || f == DaqFormat_Uint16 ? 2 : 4; }
constexpr bool   Supports(DaqFormat format, DaqComp mode) {
  if (format < DaqFormat_Int16 || format > DaqFormat_Float32) return false;
  if (mode == DaqComp_None) return true;
  return format == DaqFormat_Float32 ? mode == DaqComp_Xor : mode == DaqComp_Delta || mode == DaqComp_Dod;
}
struct PredictorState {
  uint32_t prev      = 0;
  uint32_t prevDelta = 0;
};
} // namespace Daq

#pragma once
#include "Daq.npb.h"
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
} // namespace Daq
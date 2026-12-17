#include "Daq.h"
namespace Daq {
void   StreamCodecBase::IncrementDropped() { dropped.fetch_add(1, std::memory_order_relaxed); }
size_t StreamCodecBase::Dropped() const { return dropped.load(std::memory_order_relaxed); }
bool   StreamCodecBase::ShouldProcessBatch(uint32_t time_ms, size_t count) const {
  return count != 0 && (count >= minBatch || uint32_t(time_ms - lastProcess_ms) >= maxLatency_ms);
}
} // namespace Daq

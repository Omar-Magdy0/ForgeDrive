#pragma once
#include "DaqTypes.h"
namespace Daq {
enum class DecodeEvent { Waiting, Sync, Partial, Complete, Gap, Invalid, NoSpace };
struct DecodeStats {
  uint32_t sequenceGaps = 0, counterGaps = 0, malformed = 0, transportLosses = 0, incomplete = 0, batches = 0;
};
// One consumer and one instance per stream. Keep descriptors and scratch
// storage alive and unchanged until reconfiguration. Input must not alias storage.
class StreamDecoder {
public:
  bool               Configure(size_t streamId, const ChannelInfo* channels, size_t count, unsigned char* storage, size_t capacity);
  DecodeEvent        Decode(const unsigned char* data, size_t length);
  void               TransportLost();
  bool               Synced() const { return synced; }
  const DecodeStats& Stats() const { return stats; }
  uint32_t           Rate() const { return rate; }
  uint32_t           NextCounter() const { return counter; }
  // A complete batch is available only until the next Decode or TransportLost.
  size_t   Count() const { return published; }
  uint32_t FirstCounter() const { return counter - published; }
  bool     SampleBits(size_t channel, size_t index, uint32_t& value) const;
private:
  const ChannelInfo* channels = nullptr;
  unsigned char*     storage  = nullptr;
  size_t             capacity = 0, stride = 0, syncSize = 11;
  PredictorState     states[DaqMaxChannels]{};
  DecodeStats        stats;
  uint32_t           rate = 0, counter = 0;
  uint8_t            id = 0, n = 0, sequence = 0, next = 0, count = 0, published = 0;
  bool               synced = false, anchored = false;
  void               Invalidate();
  DecodeEvent        Invalid();
  DecodeEvent        Sync(const unsigned char* data, size_t length);
  size_t             Offset(size_t channel) const;
};
} // namespace Daq

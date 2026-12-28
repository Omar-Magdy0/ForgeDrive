#pragma once
#include "Daq/DaqDecoder.h"
class DaqReceiver {
public:
  struct Stream {
    DaqStream          desc{};
    DaqChannel         channels[Daq::DaqMaxChannels]{};
    Daq::StreamDecoder decoder;
    unsigned char      storage[64 * 4 * Daq::DaqMaxChannels];
    uint32_t           latest[Daq::DaqMaxChannels]{};
    bool               hasLatest = false;
  };
  DaqReceiver()                              = default;
  DaqReceiver(const DaqReceiver&)            = delete;
  DaqReceiver& operator=(const DaqReceiver&) = delete;
  void         Reset();
  // One outstanding discovery request. Returns an unframed RPC payload.
  size_t        Request(uint32_t now, unsigned char* data, size_t capacity);
  bool          Reply(const unsigned char* data, size_t size);
  uint16_t Method() const { return method; }
  unsigned Address() const { return Daq::DaqMakeId(stream, channel); }
  void Descriptor(const unsigned char* data, size_t size);
  Daq::DecodeEvent Receive(const unsigned char* data, size_t size);
  void          Lost();
  void          Fail() { failed = true; }
  bool          Failed() const { return failed; }
  bool          Ready() const { return !failed && !method; }
  size_t        Count() const { return stream; }
  const Stream& operator[](size_t i) const { return streams[i]; }
private:
  static constexpr uint16_t Registry = 8000, GetStream = 8001, GetChannel = 8002;
  Stream                    streams[Daq::DaqMaxStreams];
  size_t                    total = 0, stream = 0, channel = 0;
  uint32_t                  sent   = 0;
  uint16_t                  method = Registry, rid = 0x8000;
  bool                      pending = false, failed = false;
};

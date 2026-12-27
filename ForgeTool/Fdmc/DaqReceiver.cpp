#include "DaqReceiver.h"
#include <cstring>
#include <pb_decode.h>
#include <pb_encode.h>
#include <type_traits>
namespace {
// Nanopb writes numeric enum fields from the wire. Check the underlying
// representation before evaluating a potentially out-of-range C++ enum.
template <typename E> auto Numeric(const E& field) {
  std::underlying_type_t<E> value;
  std::memcpy(&value, &field, sizeof value);
  return value;
}
} // namespace
void DaqReceiver::Reset() {
  total = stream = channel = 0;
  pending = failed = false;
  method           = Registry;
}
size_t DaqReceiver::Request(uint32_t now, unsigned char* data, size_t capacity) {
  if (failed || !method) return 0;
  if (pending) {
    if (now - sent >= 3000) Fail();
    return 0;
  }
  if (!data || capacity < 4) {
    Fail();
    return 0;
  }
  // The interactive RPC client uses the lower half of the request ID space.
  rid             = 0x8000 | ((rid + 1) & 0x7fff);
  data[0]         = uint8_t(method);
  data[1]         = method >> 8;
  data[2]         = uint8_t(rid);
  data[3]         = rid >> 8;
  auto        out = pb_ostream_from_buffer(data + 4, capacity - 4);
  const DaqId address{Daq::DaqMakeId(stream, channel)};
  if (method != Registry && !pb_encode(&out, &DaqId_msg, &address)) {
    Fail();
    return 0;
  }
  pending = true;
  sent    = now;
  return 4 + out.bytes_written;
}
bool DaqReceiver::Reply(const unsigned char* p, size_t len) {
  if (!p || len < 4) return false;
  const uint16_t id     = p[0] | (p[1] << 8);
  const size_t   offset = id ? 2 : 4;
  if (len < offset + 2 || !(p[offset + 1] & 128)) return false;
  if (!pending || failed || (p[offset] | (p[offset + 1] << 8)) != rid) return true;
  pending = false;
  if (id != method || len > Daq::MaxPayload) {
    Fail();
    return true;
  }
  Descriptor(p + 4, len - 4);
  return true;
}
void DaqReceiver::Descriptor(const unsigned char* data, size_t size) {
  if (!method || failed) return;
  const auto id = method;
  auto in = pb_istream_from_buffer(data, size);
  auto& s  = streams[stream];
  if (id == Registry) {
    RegistryInfo r{};
    if (!pb_decode(&in, &RegistryInfo_msg, &r) || r.streamCount > Daq::DaqMaxStreams) Fail();
    else {
      total  = r.streamCount;
      method = total ? GetStream : 0;
    }
  } else if (id == GetStream) {
    StreamRet r{};
    if (!pb_decode(&in, &StreamRet_msg, &r) || Numeric(r.error) || !r.has_stream || !r.stream.channelCount || r.stream.channelCount > Daq::DaqMaxChannels)
      Fail();
    else {
      s.desc      = r.stream;
      s.hasLatest = false;
      method      = GetChannel;
    }
  } else {
    ChannelRet r{};
    if (!pb_decode(&in, &ChannelRet_msg, &r) || Numeric(r.error) || !r.has_channel || Numeric(r.channel.format) > DaqFormat_Float32 ||
        Numeric(r.channel.comp) > DaqComp_Xor || Numeric(r.channel.packing) > DaqPacking_Simple16)
      Fail();
    else {
      s.channels[channel++] = r.channel;
      if (channel == s.desc.channelCount) {
        if (!s.decoder.Configure(stream, s.channels, channel, s.storage, sizeof s.storage)) Fail();
        else {
          channel = 0;
          method  = ++stream < total ? GetStream : 0;
        }
      }
    }
  }
}
void DaqReceiver::Lost() {
  for (size_t i = 0; i < stream; ++i) {
    streams[i].decoder.TransportLost();
    streams[i].hasLatest = false;
  }
}
Daq::DecodeEvent DaqReceiver::Receive(const unsigned char* data, size_t size) {
  if (!data || !size) { Lost(); return Daq::DecodeEvent::Invalid; }
  const auto id = Daq::DaqGetStreamId(data[0]);
  if (id >= stream) {
    if (Ready()) Lost();
    return Daq::DecodeEvent::Invalid;
  }
  auto&      s     = streams[id];
  const auto event = s.decoder.Decode(data, size);
  if (event == Daq::DecodeEvent::Complete) {
    for (size_t i = 0; i < s.desc.channelCount; ++i) s.decoder.SampleBits(i, s.decoder.Count() - 1, s.latest[i]);
    s.hasLatest = true;
  } else if (!s.decoder.Synced() || event == Daq::DecodeEvent::Sync) s.hasLatest = false;
  return event;
}

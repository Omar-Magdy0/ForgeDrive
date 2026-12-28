#include "AbfTx.h"
#include "Daq.h"
#include "DaqDecoder.h"
#include "DaqReceiver.h"
#include <algorithm>
#include <catch2/catch_test_macros.hpp>
#include <cstring>
#include <pb_decode.h>
#include <pb_encode.h>
#include <thread>
namespace {
using namespace Daq;
using Byte = unsigned char;
uint64_t ReadLE(const Byte* data, size_t size) {
  uint64_t value = 0;
  while (size) value = (value << 8) | data[--size];
  return value;
}
uint32_t Sample(const StreamDecoder& decoder, size_t channel, size_t index) {
  uint32_t bits = 0;
  REQUIRE(decoder.SampleBits(channel, index, bits));
  return bits;
}
using Event                  = CodecEvent;
constexpr DaqChannel mixed[] = {
    {"a", "", 1, 0, DaqComp_Delta, DaqFormat_Int16},
    {"b", "", 1, 0, DaqComp_Dod, DaqFormat_Uint32},
    {"c", "", 1, 0, DaqComp_None, DaqFormat_Float32},
};
constexpr DaqChannel single[]   = {{"d", "", 1, 0, DaqComp_Delta, DaqFormat_Uint32}};
constexpr DaqChannel integers[] = {
    {"a", "", 1, 0, DaqComp_Delta, DaqFormat_Int16},  {"b", "", 1, 0, DaqComp_Dod, DaqFormat_Int16},   {"c", "", 1, 0, DaqComp_Delta, DaqFormat_Uint16},
    {"d", "", 1, 0, DaqComp_Dod, DaqFormat_Uint16},   {"e", "", 1, 0, DaqComp_Delta, DaqFormat_Int32}, {"f", "", 1, 0, DaqComp_Dod, DaqFormat_Int32},
    {"g", "", 1, 0, DaqComp_Delta, DaqFormat_Uint32}, {"h", "", 1, 0, DaqComp_Dod, DaqFormat_Uint32},
};
constexpr StreamInfo streams[] = {{{"mixed"}, mixed}, {{"one"}, single}, {{"all"}, integers}};
using Mixed                    = StreamCodec<streams, 0, 7>;
using One                      = StreamCodec<streams, 1, 69>;
static_assert(std::is_same_v<Mixed::Sample, etl::tuple<int16_t, uint32_t, float>>);
static_assert(DaqMakeId(15, 15) == 255 && DaqIsValidId(0) && !DaqIsValidId(256));
struct Buffer {
  Byte                    bytes[300]{};
  Payload                 out{bytes, sizeof bytes};
  template <class C> void Frame(C& codec, uint32_t now = 0) {
    REQUIRE(codec.Process(now, out) == Event::FullFrame);
    REQUIRE(out.size() <= 254);
  }
  void Equals(std::initializer_list<Byte> expected) {
    REQUIRE(out.size() == expected.size());
    REQUIRE(std::equal(out.begin(), out.end(), expected.begin()));
  }
};
} // namespace
TEST_CASE("DAQ freezes both spans and commits only after all channels", "[daq]") {
  Mixed codec({4, 2, 2});
  REQUIRE(codec.SetSampleRate(20000));
  Buffer        b;
  StreamDecoder rx;
  Byte          storage[128];
  REQUIRE(rx.Configure(0, mixed, 3, storage, sizeof storage));
  for (int i = 0; i < 5; i++) REQUIRE(codec.Push({0, 0, 0}));
  codec.Commit(5);
  for (int i = 0; i < 4; i++) REQUIRE(codec.Push({int16_t(i - 2), 0x12345678u + i, -0.0f}, UINT32_MAX - 1 + i));
  size_t i1, c1, i2, c2;
  codec.Reserve(i1, c1, i2, c2);
  REQUIRE(i1 == 5);
  REQUIRE(c1 == 2);
  REQUIRE(i2 == 0);
  REQUIRE(c2 == 2);
  REQUIRE(codec.Channel<0>()[0] == 0);
  REQUIRE(codec.Channel<1>()[1] == 0x1234567b);
  Payload small(b.bytes, 20);
  REQUIRE(codec.Process(0, small) == Event::Error);
  REQUIRE(small.empty());
  b.Frame(codec);
  b.Equals({0, 64, 0, 254, 255, 255, 255, 32, 78, 0, 0, 254, 255, 120, 86, 52, 18, 0, 0, 0, 0});
  REQUIRE(rx.Decode(b.bytes, b.out.size()) == DecodeEvent::Sync);
  REQUIRE_FALSE(codec.SetSampleRate(1000));
  REQUIRE(codec.Push({5, 6, 7}));
  Payload tiny(b.bytes, 18);
  REQUIRE(codec.Process(0, tiny) == Event::Error);
  REQUIRE(tiny.empty());
  b.Frame(codec);
  b.Equals({0, 3, 1, 254, 255, 255, 255, 0, 0, 1, 0});
  REQUIRE(rx.Decode(b.bytes, b.out.size()) == DecodeEvent::Partial);
  REQUIRE(codec.Size() == 5);
  b.Frame(codec);
  REQUIRE(rx.Decode(b.bytes, b.out.size()) == DecodeEvent::Partial);
  REQUIRE(codec.Size() == 5);
  b.Frame(codec);
  REQUIRE(rx.Decode(b.bytes, b.out.size()) == DecodeEvent::Complete);
  REQUIRE(Sample(rx, 2, 3) == 0x80000000u);
  REQUIRE(rx.NextCounter() == 2);
  REQUIRE(codec.Size() == 1);
  REQUIRE(codec.Process(UINT32_MAX, b.out) == Event::None);
  REQUIRE(codec.Process(0, b.out) == Event::None);
  b.Frame(codec, 1);
  REQUIRE(rx.Decode(b.bytes, b.out.size()) == DecodeEvent::Sync);
  REQUIRE(ReadLE(b.bytes + 13, 4) == 0x1234567b);
  REQUIRE(ReadLE(b.bytes + 17, 4) == 1);
  REQUIRE(rx.NextCounter() == 2);
  for (int i = 0; i < 3; ++i) b.Frame(codec);
  REQUIRE(codec.Size() == 0);
  REQUIRE(codec.Process(2, b.out) == Event::None);
  REQUIRE(codec.Process(5, b.out) == Event::None);
}
TEST_CASE("DAQ resumes on the first freed slot and splits queued counter gaps", "[daq]") {
  StreamCodec<streams, 1, 6> codec({2, 0, 2});
  Buffer                     b;
  StreamDecoder              rx;
  Byte                       storage[128];
  REQUIRE(rx.Configure(1, single, 1, storage, sizeof storage));
  REQUIRE(codec.Process(0, b.out) == Event::Error);
  REQUIRE_FALSE(codec.SetSampleRate(0));
  REQUIRE(codec.SetSampleRate(50));
  for (uint32_t i = 0; i < 5; ++i) REQUIRE(codec.Push({i}, UINT32_MAX - 2 + i));
  REQUIRE_FALSE(codec.Push({5}));
  auto decode = [&](DecodeEvent event) {
    b.Frame(codec);
    REQUIRE(rx.Decode(b.bytes, b.out.size()) == event);
  };
  auto samples = [&](uint32_t first, uint32_t value, size_t count) {
    decode(DecodeEvent::Complete);
    REQUIRE(rx.FirstCounter() == first);
    REQUIRE(rx.Count() == count);
    for (size_t i = 0; i < count; ++i) {
      uint32_t bits;
      REQUIRE(rx.SampleBits(0, i, bits));
      REQUIRE(bits == value + i);
    }
  };
  decode(DecodeEvent::Sync);
  samples(UINT32_MAX - 2, 0, 2);
  REQUIRE(codec.Size() == 3);
  REQUIRE(codec.Push({6}));
  REQUIRE(codec.Push({9}, 100));
  REQUIRE_FALSE(codec.Push({10}));
  samples(UINT32_MAX, 2, 2);
  REQUIRE(codec.Push({11}));
  samples(1, 4, 1);
  decode(DecodeEvent::Sync);
  samples(3, 6, 1);
  decode(DecodeEvent::Sync);
  samples(100, 9, 1);
  REQUIRE(codec.Push({12}));
  decode(DecodeEvent::Sync);
  samples(102, 11, 2);
  REQUIRE(codec.Size() == 0);
  REQUIRE(codec.Dropped() == 2);
  REQUIRE(rx.Stats().counterGaps == 3);
  REQUIRE(codec.SetSampleRate(100));
  REQUIRE(codec.Push({42}, 108));
  REQUIRE(codec.Push({43}));
  decode(DecodeEvent::Sync);
  REQUIRE(rx.Rate() == 100);
  codec.ForceSync();
  samples(108, 42, 2);
  REQUIRE(codec.Push({44}));
  REQUIRE(codec.Push({45}));
  decode(DecodeEvent::Sync);
  REQUIRE(ReadLE(b.bytes + 11, 4) == 43);
  samples(110, 44, 2);
}
TEST_CASE("DAQ integer round trips through raw, packed and sequence wrap", "[daq]") {
  StreamCodec<streams, 2, 37> codec({32, 0, 0});
  REQUIRE(codec.SetSampleRate(40000));
  Buffer        b;
  StreamDecoder decoder;
  Byte          storage[32 * 24];
  REQUIRE(decoder.Configure(2, integers, 8, storage, sizeof storage));
  uint32_t seed = 123, values[32]{};
  for (unsigned batch = 0; batch < 68; ++batch) {
    for (unsigned i = 0; i < 32; ++i) {
      seed       = seed * 1664525u + 1013904223u;
      uint32_t x = batch % 4 == 0 ? seed : batch % 4 == 1 ? values[31] + 1u : batch % 4 == 2 ? 0x80007ff0u + i : 10u - i;
      if (batch % 4 == 1 && i) x = values[i - 1] + 1;
      values[i] = x;
      int16_t  a;
      int32_t  c;
      uint16_t u = uint16_t(x);
      std::memcpy(&a, &u, 2);
      std::memcpy(&c, &x, 4);
      REQUIRE(codec.Push({a, a, u, u, c, c, x, x}));
    }
    if (!batch) {
      b.Frame(codec);
      REQUIRE(decoder.Decode(b.bytes, b.out.size()) == DecodeEvent::Sync);
    }
    for (unsigned ch = 0; ch < 8; ++ch) {
      b.Frame(codec);
      REQUIRE(b.bytes[0] == 32 + ch);
      REQUIRE(b.bytes[1] == 31);
      REQUIRE(b.bytes[2] == uint8_t(batch * 8 + ch + 1));
      if (batch % 4 == 0) REQUIRE(b.out.size() == (ch < 4 ? 67 : 131));
      if (batch % 4 == 1) REQUIRE(b.out.size() < (ch < 4 ? 67 : 131));
      REQUIRE(decoder.Decode(b.bytes, b.out.size()) == (ch == 7 ? DecodeEvent::Complete : DecodeEvent::Partial));
      REQUIRE(decoder.Count() == (ch == 7 ? 32 : 0));
    }
    REQUIRE(decoder.FirstCounter() == batch * 32);
    for (unsigned ch = 0; ch < 8; ++ch)
      for (unsigned i = 0; i < 32; ++i) {
        uint32_t value;
        REQUIRE(decoder.SampleBits(ch, i, value));
        REQUIRE(value == (ch < 4 ? uint16_t(values[i]) : values[i]));
      }
  }
  REQUIRE(decoder.Stats().sequenceGaps == 0);
}
TEST_CASE("DAQ greedy Simple-8b selectors, padding and raw size ties", "[daq]") {
  Buffer b;
  One    codec({64, 0, 0});
  REQUIRE(codec.SetSampleRate(1));
  StreamDecoder rx;
  Byte          storage[128];
  REQUIRE(rx.Configure(1, single, 1, storage, sizeof storage));
  REQUIRE(codec.Push({0}));
  b.Frame(codec);
  REQUIRE(rx.Decode(b.bytes, b.out.size()) == DecodeEvent::Sync);
  b.Frame(codec);
  REQUIRE(rx.Decode(b.bytes, b.out.size()) == DecodeEvent::Complete);
  constexpr unsigned widths[] = {0, 0, 1, 2, 3, 4, 5, 6, 7, 8, 10, 12, 15, 20, 30, 60};
  uint32_t           x        = 0;
  for (unsigned s = 0; s < 16; ++s) {
    if (s == 1) continue; // Zero tails always select 0 first.
    const uint32_t z  = s ? 1u << widths[s - 1] : 0;
    x                += (z >> 1) ^ (0u - (z & 1));
    for (int i = 0; i < 32; ++i) REQUIRE(codec.Push({x}));
    b.Frame(codec);
    REQUIRE((b.bytes[10] >> 4) == s);
    REQUIRE(ReadLE(b.bytes + 3, 8) == (uint64_t(s) << 60 | z));
    REQUIRE(rx.Decode(b.bytes, b.out.size()) == DecodeEvent::Complete);
    REQUIRE(Sample(rx, 0, 31) == x);
  }
  REQUIRE(codec.Push({x}));
  REQUIRE(codec.Push({x}));
  b.Frame(codec);
  REQUIRE(b.out.size() == 11);
  REQUIRE(ReadLE(b.bytes + 3, 4) == x);
  REQUIRE(ReadLE(b.bytes + 7, 4) == x);
  REQUIRE(rx.Decode(b.bytes, b.out.size()) == DecodeEvent::Complete);
  for (int i = 0; i < 8; ++i) REQUIRE(codec.Push({--x}));
  b.Frame(codec);
  b.Equals({16, 7, 18, 255, 0, 0, 0, 0, 0, 0, 32});
  REQUIRE(rx.Decode(b.bytes, b.out.size()) == DecodeEvent::Complete);
}
TEST_CASE("DAQ clips to raw capacity, ring capacity and the ABF limit", "[daq]") {
  Buffer b;
  One    codec({64, 0, 10});
  REQUIRE(codec.SetSampleRate(1));
  for (unsigned i = 0; i < 64; ++i) REQUIRE(codec.Push({i * 0x80000000u}));
  b.Frame(codec);
  b.Frame(codec);
  REQUIRE(b.bytes[1] == 61);
  REQUIRE(b.out.size() == 251);
  REQUIRE(codec.Size() == 2);
  Payload shortOut(b.bytes, 11);
  REQUIRE(codec.Process(0, shortOut) == Event::FullFrame);
  REQUIRE(shortOut.size() == 11);
  REQUIRE(shortOut[1] == 1);
  StreamCodec<streams, 1, 2> tiny;
  REQUIRE(tiny.SetSampleRate(1));
  REQUIRE(tiny.Push({1}));
  b.Frame(tiny);
  b.Frame(tiny);
  REQUIRE(tiny.Size() == 0);
  for (size_t count : {0, 65}) {
    One bad({count, 0, 0});
    REQUIRE(bad.SetSampleRate(1));
    REQUIRE(bad.Push({0}));
    REQUIRE(bad.Process(0, b.out) == Event::Error);
    REQUIRE(bad.Size() == 1);
  }
}
TEST_CASE("DAQ invalidates malformed frames until a valid Sync", "[daq]") {
  Byte          sync[16]   = {16, 64, 255, 0, 0, 0, 0, 1};
  Byte          sample[32] = {16, 7, 0};
  StreamDecoder decoder;
  Byte          storage[32];
  REQUIRE(decoder.Configure(1, single, 1, storage, sizeof storage));
  auto invalid = [&](size_t n) {
    REQUIRE(decoder.Decode(sync, 15) == DecodeEvent::Sync);
    const auto event = decoder.Decode(sample, n);
    REQUIRE((event == DecodeEvent::Invalid || event == DecodeEvent::Gap));
    REQUIRE_FALSE(decoder.Synced());
    REQUIRE(decoder.Count() == 0);
  };
  REQUIRE(decoder.Decode(sample, 11) == DecodeEvent::Waiting);
  REQUIRE(decoder.Decode(sync, 14) == DecodeEvent::Invalid);
  REQUIRE(decoder.Decode(sync, 16) == DecodeEvent::Invalid);
  sync[7] = 0;
  REQUIRE(decoder.Decode(sync, 15) == DecodeEvent::Invalid);
  sync[7] = 1;
  sync[0] = 17;
  REQUIRE(decoder.Decode(sync, 15) == DecodeEvent::Invalid);
  sync[0] = 16;
  sync[1] = 65;
  REQUIRE(decoder.Decode(sync, 15) == DecodeEvent::Invalid);
  sync[1] = 64;
  for (size_t n : {0, 1, 2, 3, 4, 10, 12, 19}) invalid(n);
  sample[0] = 32;
  invalid(11);
  sample[0] = 17;
  invalid(11);
  sample[0] = 16;
  sample[1] = 128;
  invalid(11);
  sample[1] = 7;
  sample[2] = 1;
  invalid(11);
  sample[2] = 0;
  sample[3] = 1;
  invalid(11); // Zero-run payload.
  sample[3]  = 0;
  sample[4]  = 1;
  sample[10] = 0x20;
  invalid(11); // First padding slot.
  sample[4]  = 0;
  sample[10] = 0x81;
  invalid(11); // Unused high bit.
  sample[10] = 0xf0;
  invalid(11); // Too few slots.
  sample[7] = 1;
  invalid(19); // Oversized ZigZag.
  sample[7]  = 0;
  sample[10] = 0x10;
  REQUIRE(decoder.Decode(sample, 11) == DecodeEvent::Waiting);
  REQUIRE(decoder.Decode(sync, 15) == DecodeEvent::Sync);
  REQUIRE(decoder.Decode(sample, 11) == DecodeEvent::Complete);
  REQUIRE(decoder.NextCounter() == 8);
}
TEST_CASE("DAQ streams interleave, discard partial batches and recover independently", "[daq]") {
  Mixed         a({1, 0, 0});
  One           b({1, 0, 0});
  Buffer        buf;
  StreamDecoder ra, rb;
  Byte          storageA[10], storageB[4];
  REQUIRE(ra.Configure(0, mixed, 3, storageA, sizeof storageA));
  REQUIRE(rb.Configure(1, single, 1, storageB, sizeof storageB));
  REQUIRE(a.SetSampleRate(1));
  REQUIRE(b.SetSampleRate(2));
  for (int i = 0; i < 4; ++i) {
    REQUIRE(a.Push({1, 2, 3}));
    REQUIRE(b.Push({4}));
  }
  buf.Frame(a);
  REQUIRE(ra.Decode(buf.bytes, buf.out.size()) == DecodeEvent::Sync);
  buf.Frame(b);
  REQUIRE(rb.Decode(buf.bytes, buf.out.size()) == DecodeEvent::Sync);
  for (int i = 0; i < 4; ++i) {
    buf.Frame(a);
    REQUIRE(ra.Decode(buf.bytes, buf.out.size()) == DecodeEvent::Partial);
    buf.Frame(b);
    REQUIRE(rb.Decode(buf.bytes, buf.out.size()) == DecodeEvent::Complete);
    buf.Frame(a);
    if (i == 0) buf.bytes[1] = 1;
    if (i == 1) buf.bytes[0] = 2;
    if (i == 2) ra.TransportLost();
    if (i != 3) {
      REQUIRE(ra.Decode(buf.bytes, buf.out.size()) == (i == 2 ? DecodeEvent::Waiting : DecodeEvent::Invalid));
      a.ForceSync();
      buf.Frame(a);
      REQUIRE(ra.Decode(buf.bytes, buf.out.size()) == DecodeEvent::Waiting);
      buf.Frame(a);
      REQUIRE(ra.Decode(buf.bytes, buf.out.size()) == DecodeEvent::Sync);
      REQUIRE(ra.NextCounter() == i + 1u);
    } else {
      REQUIRE(ra.Decode(buf.bytes, buf.out.size()) == DecodeEvent::Partial);
      buf.Frame(a);
      REQUIRE(ra.Decode(buf.bytes, buf.out.size()) == DecodeEvent::Complete);
    }
  }
  REQUIRE(ra.NextCounter() == rb.NextCounter());
}
namespace {
struct UsbStub {
  static inline Byte   bytes[259];
  static inline size_t pos, limit;
  static size_t        Write(const Byte* data, size_t n) {
    n = std::min(n, limit);
    std::memcpy(bytes + pos, data, n);
    pos += n;
    return n;
  }
  static void Flush() {}
};
} // namespace
TEST_CASE("DAQ retains an ABF frame over blocked and partial USB writes", "[daq]") {
  One codec({8, 0, 0});
  REQUIRE(codec.SetSampleRate(1234));
  for (unsigned i = 0; i < 8; ++i) REQUIRE(codec.Push({i}));
  AbfTx         tx;
  Payload       out(tx.Payload(), ABF_MAX_PAYLOAD);
  StreamDecoder rx;
  Byte          storage[128];
  REQUIRE(rx.Configure(1, single, 1, storage, sizeof storage));
  AbfReader reader;
  Abf_InitReader(&reader);
  Byte    decoded[254]{};
  AbfRead frame{};
  frame.bBuf   = decoded;
  frame.bBufSz = sizeof decoded;
  for (auto result : {DecodeEvent::Sync, DecodeEvent::Complete}) {
    REQUIRE(codec.Process(0, out) == Event::FullFrame);
    REQUIRE(tx.Prepare(AbfId_DaqCodec, out.size()));
    UsbStub::pos = UsbStub::limit = 0;
    REQUIRE_FALSE(tx.Send<UsbStub>());
    REQUIRE_FALSE(tx.Prepare(AbfId_Rpc, 1));
    UsbStub::limit = 3;
    REQUIRE_FALSE(tx.Send<UsbStub>());
    UsbStub::limit = 259;
    REQUIRE(tx.Send<UsbStub>());
    REQUIRE(UsbStub::pos == out.size() + 5);
    REQUIRE(Abf_Read(&reader, UsbStub::bytes, UsbStub::pos, &frame) == AbfReadEvent_Frame);
    auto hdr = Abf_HdrDecode(frame.hdr);
    REQUIRE(hdr.id == AbfId_DaqCodec);
    REQUIRE(rx.Decode(decoded, hdr.sz) == result);
  }
  REQUIRE(Sample(rx, 0, 7) == 7);
}
TEST_CASE("DAQ SPSC publication keeps counter and channels coherent", "[daq]") {
  Mixed codec({4, 7, 0});
  REQUIRE(codec.SetSampleRate(1000));
  Buffer        b;
  StreamDecoder rx;
  Byte          storage[128];
  REQUIRE(rx.Configure(0, mixed, 3, storage, sizeof storage));
  std::atomic<bool> done{false};
  std::thread       producer([&] {
    for (uint32_t i = 0; i < 15000; ++i) {
      codec.Push({int16_t(i), 2 * i, float(i)}, i);
      if (i % 4 == 0) std::this_thread::yield();
    }
    done = true;
  });
  bool              ok       = true;
  size_t            received = 0;
  while (!done || codec.Size()) {
    auto e = codec.Process(1, b.out);
    if (e == Event::None) continue;
    if (e == Event::Error) {
      ok = false;
      break;
    }
    auto result = rx.Decode(b.bytes, b.out.size());
    if (result != DecodeEvent::Sync && result != DecodeEvent::Partial && result != DecodeEvent::Complete) ok = false;
    if (result == DecodeEvent::Complete) {
      received += rx.Count();
      for (size_t i = 0; i < rx.Count(); ++i) {
        const uint32_t tick = rx.FirstCounter() + i;
        uint32_t       first, second;
        if (!rx.SampleBits(0, i, first) || !rx.SampleBits(1, i, second) || first != tick || second != 2 * tick) ok = false;
      }
    }
  }
  producer.join();
  REQUIRE(ok);
  REQUIRE(received + codec.Dropped() == 15000);
}
TEST_CASE("DAQ encodes all 64 samples across signed boundaries and counter wrap", "[daq]") {
  static constexpr DaqChannel  narrow[]   = {{"v", "", 1, 0, DaqComp_Dod, DaqFormat_Int16}};
  static constexpr StreamInfo  registry[] = {{{"s"}, narrow}};
  StreamCodec<registry, 0, 66> codec({64, 0, 0});
  REQUIRE(codec.SetSampleRate(123));
  Buffer        b;
  StreamDecoder rx;
  Byte          storage[128];
  REQUIRE(rx.Configure(0, narrow, 1, storage, sizeof storage));
  for (unsigned i = 0; i < 64; ++i) {
    const int16_t v = i < 32 ? int16_t(INT16_MAX - 31 + i) : int16_t(INT16_MIN + int(i) - 32);
    REQUIRE(codec.Push({v}, UINT32_MAX - 31 + i));
  }
  b.Frame(codec);
  REQUIRE(rx.Decode(b.bytes, b.out.size()) == DecodeEvent::Sync);
  b.Frame(codec);
  REQUIRE(b.bytes[1] == 63);
  REQUIRE(rx.Decode(b.bytes, b.out.size()) == DecodeEvent::Complete);
  REQUIRE(Sample(rx, 0, 31) == 32767);
  REQUIRE(Sample(rx, 0, 32) == 32768);
  REQUIRE(rx.NextCounter() == 32);
  REQUIRE(codec.Push({-32736}));
  b.Frame(codec);
  REQUIRE(rx.Decode(b.bytes, b.out.size()) == DecodeEvent::Complete);
  REQUIRE(rx.NextCounter() == 33);
}
TEST_CASE("DAQ represents maximum ZigZag in a single 60-bit slot", "[daq]") {
  One codec({8, 0, 0});
  REQUIRE(codec.SetSampleRate(1));
  Buffer        b;
  StreamDecoder rx;
  Byte          storage[128];
  REQUIRE(rx.Configure(1, single, 1, storage, sizeof storage));
  REQUIRE(codec.Push({0}));
  b.Frame(codec);
  REQUIRE(rx.Decode(b.bytes, b.out.size()) == DecodeEvent::Sync);
  b.Frame(codec);
  REQUIRE(rx.Decode(b.bytes, b.out.size()) == DecodeEvent::Complete);
  for (unsigned i = 0; i < 8; ++i) REQUIRE(codec.Push({0x80000000u}));
  b.Frame(codec);
  b.Equals({16, 7, 2, 255, 255, 255, 255, 0, 0, 0, 240, 0, 0, 0, 0, 0, 0, 0, 0});
  REQUIRE(rx.Decode(b.bytes, b.out.size()) == DecodeEvent::Complete);
  REQUIRE(Sample(rx, 0, 0) == 0x80000000u);
}
TEST_CASE("DAQ decoder bounds storage and discards interrupted batches", "[daq]") {
  Byte          storage[10];
  StreamDecoder d;
  REQUIRE_FALSE(d.Configure(16, mixed, 3, storage, sizeof storage));
  REQUIRE_FALSE(d.Configure(0, mixed, 3, storage, 9));
  auto bad = mixed[2];
  bad.comp = DaqComp_Dod;
  REQUIRE_FALSE(d.Configure(0, &bad, 1, storage, sizeof storage));
  REQUIRE(d.Configure(0, mixed, 3, storage, sizeof storage));
  Byte sync[21] = {0, 64, 255, 255, 255, 255, 255, 1};
  Byte a[]      = {0, 0, 0, 1, 0};
  Byte b[]      = {1, 0, 1, 2, 0, 0, 0};
  Byte c[]      = {2, 0, 2, 0, 0, 0, 128};
  REQUIRE(d.Decode(a, sizeof a) == DecodeEvent::Waiting);
  REQUIRE(d.Decode(sync, 20) == DecodeEvent::Invalid);
  REQUIRE(d.Decode(sync, 21) == DecodeEvent::Sync);
  REQUIRE(d.Decode(a, sizeof a) == DecodeEvent::Partial);
  REQUIRE(d.Decode(c, sizeof c) == DecodeEvent::Gap);
  REQUIRE(d.Stats().incomplete == 1);
  REQUIRE(d.Decode(b, sizeof b) == DecodeEvent::Waiting);
  REQUIRE(d.Decode(sync, 21) == DecodeEvent::Sync);
  REQUIRE(d.Decode(b, sizeof b) == DecodeEvent::Gap);
  REQUIRE(d.Decode(sync, 21) == DecodeEvent::Sync);
  REQUIRE(d.Decode(a, sizeof a) == DecodeEvent::Partial);
  b[1] = 1;
  REQUIRE(d.Decode(b, sizeof b) == DecodeEvent::Invalid);
  b[1] = 0;
  REQUIRE(d.Decode(sync, 21) == DecodeEvent::Sync);
  a[1] = 1;
  REQUIRE(d.Decode(a, sizeof a) == DecodeEvent::NoSpace);
  a[1] = 0;
  REQUIRE(d.Decode(sync, 21) == DecodeEvent::Sync);
  REQUIRE(d.Decode(a, sizeof a) == DecodeEvent::Partial);
  REQUIRE(d.Decode(b, sizeof b) == DecodeEvent::Partial);
  REQUIRE(d.Decode(c, sizeof c) == DecodeEvent::Complete);
  REQUIRE(d.FirstCounter() == UINT32_MAX);
  REQUIRE(d.NextCounter() == 0);
  uint32_t value;
  REQUIRE(d.SampleBits(2, 0, value));
  REQUIRE(value == 0x80000000u);
  REQUIRE_FALSE(d.SampleBits(3, 0, value));
  REQUIRE_FALSE(d.SampleBits(2, 1, value));
  REQUIRE(d.Decode(sync, 21) == DecodeEvent::Sync);
  REQUIRE(d.Stats().counterGaps == 1);
  REQUIRE(d.Stats().sequenceGaps == 3);
  REQUIRE_FALSE(d.SampleBits(0, 0, value));
  d.TransportLost();
  REQUIRE(d.Decode(a, sizeof a) == DecodeEvent::Waiting);
  REQUIRE(d.Stats().transportLosses == 1);
}
TEST_CASE("DAQ discovery correlates replies and routes independent streams", "[daq]") {
  DaqReceiver receiver;
  Byte        bytes[254];
  auto        exchange = [&](unsigned method, unsigned address, const pb_msgdesc_t* desc, const void* response) {
    const auto n = receiver.Request(1, bytes, sizeof bytes);
    REQUIRE(n >= 4);
    REQUIRE(ReadLE(bytes, 2) == method);
    REQUIRE((bytes[3] & 128) != 0);
    REQUIRE(receiver.Request(2, bytes, sizeof bytes) == 0);
    if (method != 8000) {
      DaqId arg{};
      auto  in = pb_istream_from_buffer(bytes + 4, n - 4);
      REQUIRE(pb_decode(&in, &DaqId_msg, &arg));
      REQUIRE(arg.daqId == address);
    }
    Byte manual[] = {64, 31, 1, 0};
    REQUIRE_FALSE(receiver.Reply(manual, 4));
    auto out = pb_ostream_from_buffer(bytes + 4, sizeof bytes - 4);
    REQUIRE(pb_encode(&out, desc, response));
    REQUIRE(receiver.Reply(bytes, 4 + out.bytes_written));
    REQUIRE(receiver.Reply(bytes, 4 + out.bytes_written));
  };
  RegistryInfo registry{2};
  exchange(8000, 0, &RegistryInfo_msg, &registry);
  for (unsigned s = 0; s < 2; ++s) {
    StreamRet r{DaqError_None, true, streams[s].desc};
    exchange(8001, s << 4, &StreamRet_msg, &r);
    for (unsigned i = 0; i < r.stream.channelCount; ++i) {
      ChannelRet c{DaqError_None, true, streams[s].channels[i]};
      exchange(8002, (s << 4) + i, &ChannelRet_msg, &c);
    }
  }
  REQUIRE(receiver.Ready());
  Mixed a({1, 0, 0});
  One   b({1, 0, 0});
  REQUIRE(a.SetSampleRate(4000));
  REQUIRE(b.SetSampleRate(20000));
  REQUIRE(a.Push({1, 2, 3}));
  REQUIRE(b.Push({4}));
  Buffer buf;
  auto   send = [&](auto& codec) {
    buf.Frame(codec);
    receiver.Receive(buf.bytes, buf.out.size());
  };
  send(a);
  send(b);
  send(a);
  send(b);
  REQUIRE_FALSE(receiver[0].hasLatest);
  REQUIRE(receiver[1].latest[0] == 4);
  send(a);
  send(a);
  REQUIRE(receiver[0].hasLatest);
  REQUIRE(receiver[0].latest[1] == 2);
  REQUIRE(receiver[0].decoder.Rate() == 4000);
  receiver.Lost();
  REQUIRE_FALSE(receiver[0].hasLatest);
  REQUIRE_FALSE(receiver[1].decoder.Synced());
  receiver.Reset();
  registry.streamCount = 1;
  exchange(8000, 0, &RegistryInfo_msg, &registry);
  StreamRet floatStream{DaqError_None, true, {"float", 1}};
  exchange(8001, 0, &StreamRet_msg, &floatStream);
  ChannelRet floatChannel{DaqError_None, true, {"v", "V", 1, 0, DaqComp_Xor, DaqFormat_Float32, DaqPacking_Simple16}};
  exchange(8002, 0, &ChannelRet_msg, &floatChannel);
  REQUIRE(receiver.Ready());
  REQUIRE(receiver[0].channels[0].comp == DaqComp_Xor);
  REQUIRE(receiver[0].channels[0].packing == DaqPacking_Simple16);
  receiver.Reset();
  registry.streamCount = 17;
  exchange(8000, 0, &RegistryInfo_msg, &registry);
  REQUIRE(receiver.Failed());
  receiver.Reset();
  REQUIRE(receiver.Request(UINT32_MAX, bytes, sizeof bytes) == 4);
  REQUIRE(receiver.Request(3000, bytes, sizeof bytes) == 0);
  REQUIRE(receiver.Failed());
}
TEST_CASE("DAQ discovery rejects corrupt descriptors and ignores stale request IDs", "[daq]") {
  DaqReceiver receiver;
  Byte        p[32];
  REQUIRE(receiver.Request(0, p, sizeof p) == 4);
  p[2]++;
  REQUIRE(receiver.Reply(p, 4));
  REQUIRE_FALSE(receiver.Ready());
  p[2]--;
  p[4] = 8;
  p[5] = 1;
  REQUIRE(receiver.Reply(p, 6));
  REQUIRE(receiver.Request(1, p, sizeof p) == 4);
  // StreamRet.stream.channelCount = 1
  const Byte stream[] = {18, 2, 16, 1};
  std::memcpy(p + 4, stream, sizeof stream);
  REQUIRE(receiver.Reply(p, 8));
  REQUIRE(receiver.Request(2, p, sizeof p) == 4);
  // ChannelRet.channel.format is outside the generated enum.
  const Byte channel[] = {18, 2, 48, 127};
  std::memcpy(p + 4, channel, sizeof channel);
  REQUIRE(receiver.Reply(p, 8));
  REQUIRE(receiver.Failed());
  REQUIRE(receiver.Count() == 0);
}
TEST_CASE("DAQ Float32 XOR preserves bits across fallback, wrap, loss and Sync", "[daq]") {
  static constexpr DaqChannel channels[] = {{"v", "V", 1, 0, DaqComp_Xor, DaqFormat_Float32}};
  static constexpr StreamInfo registry[] = {{{"float"}, channels}};
  static_assert(!Supports(DaqFormat_Uint32, DaqComp_Xor));
  static_assert(!Supports(DaqFormat_Float32, DaqComp_Delta));
  StreamCodec<registry, 0, 11> codec({8, 0, 0});
  REQUIRE(codec.SetSampleRate(1000));
  StreamDecoder decoder;
  Byte          storage[32];
  REQUIRE(decoder.Configure(0, channels, 1, storage, sizeof storage));
  Buffer b;
  auto   push = [&](uint32_t bits) {
    float x;
    std::memcpy(&x, &bits, sizeof x);
    REQUIRE(codec.Push({x}));
  };
  auto sync = [&](uint32_t seed) {
    b.Frame(codec);
    REQUIRE(b.out.size() == 15);
    REQUIRE(ReadLE(b.bytes + 11, 4) == seed);
    REQUIRE(decoder.Decode(b.bytes, b.out.size()) == DecodeEvent::Sync);
  };
  auto check = [&](const uint32_t (&bits)[8]) {
    REQUIRE(decoder.Decode(b.bytes, b.out.size()) == DecodeEvent::Complete);
    for (unsigned i = 0; i < 8; ++i) {
      uint32_t actual;
      REQUIRE(decoder.SampleBits(0, i, actual));
      REQUIRE(actual == bits[i]);
    }
  };
  uint32_t values[8];
  for (unsigned i = 0; i < 8; ++i) push(values[i] = 0x3f800000u ^ (i & 1));
  sync(values[0]);
  b.Frame(codec);
  b.Equals({0, 7, 1, 254, 0, 0, 0, 0, 0, 0, 32});
  check(values);
  const uint32_t special[] = {0, 0x80000000, 1, 0x807fffff, 0x7f800000, 0xff800000, 0x7fc12345, 0xffc54321};
  for (auto bits : special) push(bits);
  b.Frame(codec);
  REQUIRE(b.out.size() == 35);
  check(special);
  for (unsigned i = 0; i < 8; ++i) push(values[i] = special[7] ^ ((i + 1) & 1));
  b.Frame(codec);
  b.Equals({0, 7, 3, 255, 0, 0, 0, 0, 0, 0, 32});
  check(values);
  codec.ForceSync();
  for (auto& x : values) push(x = 0x80000000u);
  sync(special[7]);
  b.Frame(codec);
  check(values);
  for (unsigned i = 0; i < 8; ++i) push(0);
  b.Frame(codec); // Lose this Samples frame.
  for (unsigned i = 0; i < 8; ++i) push(1);
  b.Frame(codec);
  REQUIRE(decoder.Decode(b.bytes, b.out.size()) == DecodeEvent::Gap);
  codec.ForceSync();
  for (auto& x : values) push(x = 1);
  sync(1);
  b.Frame(codec);
  check(values);
  REQUIRE(decoder.Stats().counterGaps == 1);
}
namespace {
template <DaqPacking P> inline constexpr DaqChannel packedChannels[] = {{"a", "", 1, 0, DaqComp_Delta, DaqFormat_Uint32, P}};
template <DaqPacking P> inline constexpr StreamInfo packedStreams[]  = {{{"packed"}, packedChannels<P>}};
template <DaqPacking P> void                        CheckPacking() {
  StreamCodec<packedStreams<P>, 0, 37> codec({32, 0, 0});
  StreamDecoder                        rx;
  Byte                                 storage[128];
  Buffer                               b;
  REQUIRE(rx.Configure(0, packedChannels<P>, 1, storage, sizeof storage));
  REQUIRE(codec.SetSampleRate(1));
  uint32_t x    = 0;
  auto     send = [&] {
    b.Frame(codec);
    return rx.Decode(b.bytes, b.out.size());
  };
  REQUIRE(codec.Push({x}));
  REQUIRE(send() == DecodeEvent::Sync);
  REQUIRE(send() == DecodeEvent::Complete);
  // Independent slot widths, in order. A is 10 bits, E is 14 and S is 28.
  constexpr const char* s9[]  = {"1111111111111111111111111111", "22222222222222", "333333333", "4444444", "55555", "7777", "999", "EE", "S"};
  constexpr const char* s16[] = {"1111111111111111111111111111",
                                 "222222211111111111111",
                                 "111111122222221111111",
                                 "111111111111112222222",
                                 "22222222222222",
                                 "433333333",
                                 "34444333",
                                 "4444444",
                                 "555544",
                                 "445555",
                                 "66655",
                                 "55666",
                                 "7777",
                                 "A99",
                                 "EE",
                                 "S"};
  const unsigned        cases = P == DaqPacking_BP ? 33 : P == DaqPacking_Simple9 ? 9 : 16;
  for (unsigned s = 0; s < cases; ++s) {
    CAPTURE(P, s);
    const char* pattern = P == DaqPacking_BP ? "" : P == DaqPacking_Simple9 ? s9[s] : s16[s];
    uint32_t    values[32];
    unsigned    total = 0;
    for (unsigned i = 0; i < 32; ++i) {
      const char c = *pattern;
      if (c) ++pattern;
      const unsigned bits  = P == DaqPacking_BP ? s : c == 'S' ? 28 : c == 'E' ? 14 : c == 'A' ? 10 : c ? c - '0' : 0;
      total               += bits;
      const auto z         = uint32_t((uint64_t(1) << bits) - 1);
      x                   += (z >> 1) ^ (0u - (z & 1));
      values[i]            = x;
      REQUIRE(codec.Push({x}));
    }
    REQUIRE(send() == DecodeEvent::Complete);
    if constexpr (P == DaqPacking_BP) {
      if (s == 32) REQUIRE(b.out.size() == 131);
      else {
        REQUIRE(b.out.size() == 4 + 4 * s);
        REQUIRE(b.bytes[3] == s);
        for (size_t j = 4; j < b.out.size(); ++j) REQUIRE(b.bytes[j] == 255);
      }
    } else {
      REQUIRE(ReadLE(b.bytes + 3, 4) == ((uint32_t(s) << 28) | ((1u << total) - 1)));
    }
    for (unsigned i = 0; i < 32; ++i) {
      uint32_t result;
      REQUIRE(rx.SampleBits(0, i, result));
      REQUIRE(result == values[i]);
    }
  }
  // A late full-width residual forces rollback of earlier packed words.
  for (unsigned i = 0; i < 32; ++i) {
    if (i == 30) x ^= 0x80000000u;
    REQUIRE(codec.Push({x}));
  }
  REQUIRE(send() == DecodeEvent::Complete);
  REQUIRE(b.out.size() == 131);
  for (unsigned i = 0; i < 9; ++i) REQUIRE(codec.Push({--x}));
  REQUIRE(send() == DecodeEvent::Complete);
  uint32_t result;
  REQUIRE(rx.SampleBits(0, 8, result));
  REQUIRE(result == x);
  if constexpr (P == DaqPacking_BP) b.Equals({0, 8, 36, 1, 255, 1});
}
} // namespace
TEST_CASE("DAQ fixed width packs all widths, including zero and partial bytes", "[daq]") { CheckPacking<DaqPacking_BP>(); }
TEST_CASE("DAQ Simple-9 handles every selector and late overflow", "[daq]") { CheckPacking<DaqPacking_Simple9>(); }
TEST_CASE("DAQ Simple-16 handles every mixed-width selector and late overflow", "[daq]") { CheckPacking<DaqPacking_Simple16>(); }
TEST_CASE("DAQ rejects malformed BP, Simple-9 and Simple-16 bodies", "[daq]") {
  StreamDecoder rx;
  Byte          storage[128];
  Byte          sync[15] = {0, 64, 0, 0, 0, 0, 0, 1};
  auto          reject   = [&](DaqPacking packing, std::initializer_list<Byte> body) {
    auto channel    = single[0];
    channel.packing = packing;
    REQUIRE(rx.Configure(0, &channel, 1, storage, sizeof storage));
    REQUIRE(rx.Decode(sync, 15) == DecodeEvent::Sync);
    Byte frame[32] = {0, 8, 1};
    std::copy(body.begin(), body.end(), frame + 3);
    REQUIRE(rx.Decode(frame, 3 + body.size()) == DecodeEvent::Invalid);
    REQUIRE_FALSE(rx.Synced());
    REQUIRE(rx.Count() == 0);
  };
  reject(DaqPacking_BP, {33});
  reject(DaqPacking_BP, {0, 0});
  reject(DaqPacking_BP, {1, 0});
  reject(DaqPacking_BP, {1, 0, 2});
  reject(DaqPacking_Simple9, {0, 0, 0, 0x90});
  reject(DaqPacking_Simple9, {0, 0, 0, 0x28});
  reject(DaqPacking_Simple16, {0, 0, 0, 0xf0});
  reject(DaqPacking_Simple16, {0, 0, 0});
  reject(DaqPacking_Simple16, {0, 2, 0, 0});
  reject(DaqPacking_Simple16, {0, 0, 0, 0, 0, 0, 0, 0});
}
TEST_CASE("DAQ mixes packing modes independently of predictors within one batch", "[daq]") {
  static constexpr DaqChannel  channels[] = {{"a", "", 1, 0, DaqComp_Dod, DaqFormat_Int16, DaqPacking_BP},
                                             {"b", "", 1, 0, DaqComp_Xor, DaqFormat_Float32, DaqPacking_Simple9},
                                             {"c", "", 1, 0, DaqComp_Delta, DaqFormat_Uint16, DaqPacking_Simple16},
                                             {"d", "", 1, 0, DaqComp_Delta, DaqFormat_Int32}};
  static constexpr StreamInfo  registry[] = {{{"packed"}, channels}};
  StreamCodec<registry, 0, 17> codec({13, 0, 0});
  StreamDecoder                rx;
  Byte                         storage[13 * 12];
  Buffer                       b;
  REQUIRE(codec.SetSampleRate(1000));
  REQUIRE(rx.Configure(0, channels, 4, storage, sizeof storage));
  for (unsigned batch = 0; batch < 4; ++batch) {
    for (unsigned i = 0; i < 13; ++i) {
      unsigned t = batch * 13 + i;
      float    x;
      uint32_t bits = 0x3f800000u + t;
      std::memcpy(&x, &bits, 4);
      REQUIRE(codec.Push({int16_t(t), x, uint16_t(100 - t), -int32_t(t)}));
    }
    if (!batch) {
      b.Frame(codec);
      REQUIRE(rx.Decode(b.bytes, b.out.size()) == DecodeEvent::Sync);
    }
    for (unsigned ch = 0; ch < 4; ++ch) {
      b.Frame(codec);
      REQUIRE(b.bytes[1] == 12);
      REQUIRE(b.out.size() < 3 + 13 * Width(channels[ch].format));
      REQUIRE(rx.Decode(b.bytes, b.out.size()) == (ch == 3 ? DecodeEvent::Complete : DecodeEvent::Partial));
    }
    for (unsigned i = 0; i < 13; ++i) {
      const uint32_t t          = batch * 13 + i;
      const uint32_t expected[] = {t, 0x3f800000u + t, 100 - t, 0u - t};
      for (unsigned ch = 0; ch < 4; ++ch) {
        uint32_t x;
        REQUIRE(rx.SampleBits(ch, i, x));
        REQUIRE(x == expected[ch]);
      }
    }
  }
}
#ifdef TEST_DAQ_TOOL
#include "DaqTool.h"
#include <H5Cpp.h>
#include <filesystem>
namespace {
void Discover(DaqTool& tool) {
  auto descriptor = [&](const pb_msgdesc_t* message, const void* value) {
    Byte data[254];
    auto out = pb_ostream_from_buffer(data, sizeof data);
    REQUIRE(pb_encode(&out, message, value));
    tool.registry.Descriptor(data, out.bytes_written);
  };
  RegistryInfo info{2};
  descriptor(&RegistryInfo_msg, &info);
  for (unsigned i = 0; i < 2; ++i) {
    StreamRet stream{DaqError_None, true, streams[i].desc};
    descriptor(&StreamRet_msg, &stream);
    for (unsigned j = 0; j < stream.stream.channelCount; ++j) {
      ChannelRet channel{DaqError_None, true, streams[i].channels[j]};
      descriptor(&ChannelRet_msg, &channel);
    }
  }
  REQUIRE(tool.registry.Ready());
  tool.Configure();
}
} // namespace
TEST_CASE("DaqTool records independent physical streams without a plot consumer", "[daq]") {
  DaqTool tool(1);
  Discover(tool);
  tool.streams[0].selected[1] = false;
  const auto path             = std::filesystem::temp_directory_path() / ("daq-" + std::to_string(DaqTool::Clock::now().time_since_epoch().count()) + ".h5");
  auto       wait             = [&] {
    while (tool.Busy()) {
      tool.UpdateRecording();
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
  };
  REQUIRE(tool.Start(path.string()));
  wait();
  REQUIRE(tool.Recording());
  Mixed pwm({1, 0, 0});
  One   xmc({1, 0, 0});
  REQUIRE(pwm.SetSampleRate(20000));
  REQUIRE(xmc.SetSampleRate(4000));
  Buffer buffer;
  auto   send = [&](auto& codec, unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
      buffer.Frame(codec);
      tool.Receive(buffer.bytes, buffer.out.size());
    }
  };
  REQUIRE(pwm.Push({-16384, 0, 1.25f}, UINT32_MAX));
  REQUIRE(xmc.Push({0x80000000}));
  send(pwm, 4);
  send(xmc, 2);
  REQUIRE(pwm.Push({16384, 0, 2.f}, 0));
  send(pwm, 3);
  REQUIRE(pwm.Push({0, 0, 3.f}, 3));
  send(pwm, 4);
  REQUIRE(tool.streams[0].missing == 2);
  REQUIRE(tool.streams[0].skipped == 2);
  REQUIRE(tool.Stop());
  wait();
  REQUIRE(tool.Stats().persistedRows == 4);
  REQUIRE(tool.Stats().droppedRows == 0);
  {
    H5::H5File file(path.string(), H5F_ACC_RDONLY);
    float      values[3]{};
    int64_t    times[3]{};
    uint8_t    gaps[3]{};
    file.openDataSet("/groups/stream_0/time_ns").read(times, H5::PredType::NATIVE_INT64);
    file.openDataSet("/groups/stream_0/signals/0_a").read(values, H5::PredType::NATIVE_FLOAT);
    file.openDataSet("/groups/stream_0/signals/gap").read(gaps, H5::PredType::NATIVE_UINT8);
    REQUIRE(times[0] == 0);
    REQUIRE(times[1] == 50000);
    REQUIRE(times[2] == 200000);
    REQUIRE(values[0] == -0.5f);
    REQUIRE(values[1] == 0.5f);
    REQUIRE(gaps[2] == 1);
    REQUIRE_FALSE(file.nameExists("/groups/stream_0/signals/1_b"));
    file.openDataSet("/groups/stream_1/signals/0_d").read(values, H5::PredType::NATIVE_FLOAT);
    REQUIRE(values[0] == 0.5f);
  }
  std::filesystem::remove(path);
  REQUIRE(tool.Start((path / "missing").string()));
  wait();
  REQUIRE_FALSE(tool.Recording());
  REQUIRE_FALSE(tool.error.empty());
}
TEST_CASE("DaqTool sustains concurrent plotting and recording across independent streams", "[daq]") {
  DaqTool tool;
  Discover(tool);
  const auto path = std::filesystem::temp_directory_path() / ("daq-stress-" + std::to_string(DaqTool::Clock::now().time_since_epoch().count()) + ".h5");
  REQUIRE(tool.Start(path.string(), 128));
  while (tool.Busy()) {
    tool.UpdateRecording();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  REQUIRE(tool.Recording());
  Mixed pwm({5, 0, 0});
  One   xmc({1, 0, 0});
  REQUIRE(pwm.SetSampleRate(20000));
  REQUIRE(xmc.SetSampleRate(4000));
  std::jthread display([&](std::stop_token stop) {
    while (!stop.stop_requested()) {
      tool.UpdatePlot();
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
    }
  });
  Buffer       buffer;
  auto         send = [&](auto& codec, unsigned count) {
    for (unsigned i = 0; i < count; ++i) {
      buffer.Frame(codec);
      tool.Receive(buffer.bytes, buffer.out.size());
    }
  };
  const auto start = DaqTool::Clock::now();
  for (unsigned batch = 0; batch < 20000; ++batch) {
    for (unsigned j = 0; j < 5; ++j) REQUIRE(pwm.Push({int16_t(j), batch, float(j)}));
    REQUIRE(xmc.Push({batch}));
    send(pwm, batch ? 3 : 4);
    send(xmc, batch ? 1 : 2);
    if (batch % 1000 == 0) {
      RtPlot::Settings settings;
      settings.decimation = 1 + batch / 1000;
      tool.streams[0].plot->RequestConfigure(settings);
      REQUIRE(tool.Stats().droppedRows == 0);
    }
  }
  display.request_stop();
  display.join();
  REQUIRE(tool.Stop());
  while (tool.Busy()) {
    tool.UpdateRecording();
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  }
  auto       stats   = tool.Stats();
  const auto seconds = std::chrono::duration<double>(DaqTool::Clock::now() - start).count();
  UNSCOPED_INFO("Rows/s including finalization " << stats.persistedRows / seconds << " peak " << stats.peakRows);
  REQUIRE(tool.streams[0].rows == 100000);
  REQUIRE(tool.streams[1].rows == 20000);
  REQUIRE(tool.errors == 0);
  REQUIRE(stats.persistedRows == 120000);
  REQUIRE(stats.droppedRows == 0);
  std::filesystem::remove(path);
}
#endif

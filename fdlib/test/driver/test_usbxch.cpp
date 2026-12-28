#include "Abf.h"
#include "SilServer.h"
#include "Usbxch.h"
#include <catch2/catch_test_macros.hpp>
#include <array>
#include <string>

namespace {
using Link = Fd::Link;
struct Rx {
  SilServer& socket = SilServer::Instance();
  void* first = nullptr;
  void* second = nullptr;
  uint16_t a = 0;
  uint16_t b = 0;

  Rx() {
    socket.input.clear();
    socket.offset = 0;
    socket.limit = SIZE_MAX;
    Link::Init();
  }
  bool Reserve() { return Link::ReadReserve(&first, &a, &second, &b); }
  AbfReadEvent ReadFragment(AbfReader& reader, AbfRead& frame) const {
    return Abf_Read(&reader, static_cast<unsigned char*>(a ? first : second), a ? a : b, &frame);
  }
  std::string Bytes() const {
    std::string result;
    if (a) result.append(static_cast<const char*>(first), a);
    if (b) result.append(static_cast<const char*>(second), b);
    return result;
  }
  void AdvanceToWrap() {
    socket.input.append(124, 'x');
    REQUIRE(Link::ReadAvailable() == 124);
    REQUIRE(Link::ReadCommit(124));
  }
};
}

TEST_CASE_METHOD(Rx, "Usbxch preserves the unread prefix and rejects overcommit", "[usbxch]") {
  REQUIRE_FALSE(Reserve());
  REQUIRE(first == nullptr);
  REQUIRE(second == nullptr);
  REQUIRE(a == 0);
  REQUIRE(b == 0);
  REQUIRE(Link::ReadCommit(0));
  REQUIRE_FALSE(Link::ReadCommit(1));
  socket.input = "ABCDEF";
  REQUIRE(Reserve());
  REQUIRE(Bytes() == "ABCDEF");
  REQUIRE(b == 0);
  REQUIRE(Link::ReadCommit(2));
  REQUIRE(Reserve());
  REQUIRE(Bytes() == "CDEF");
  REQUIRE(Link::ReadCommit(0));
  socket.input += "GH";
  REQUIRE(Link::ReadAvailable() == 6);
  REQUIRE(Bytes() == "CDEF");
  REQUIRE_FALSE(Link::ReadCommit(SIZE_MAX));
  REQUIRE_FALSE(Link::ReadCommit(7));
  REQUIRE(Reserve());
  REQUIRE(Bytes() == "CDEFGH");
  REQUIRE(Link::ReadCommit(0));
  unsigned char data[6];
  REQUIRE(Link::Read(data, sizeof(data)) == 6);
  REQUIRE(std::memcmp(data, "CDEFGH", 6) == 0);
  REQUIRE_FALSE(Reserve());
}

TEST_CASE_METHOD(Rx, "Usbxch wraps and consumes across the boundary", "[usbxch]") {
  AdvanceToWrap();
  socket.input += "ABCDEFGH";
  REQUIRE(Reserve());
  REQUIRE(a == 4);
  REQUIRE(b == 4);
  REQUIRE(Link::ReadCommit(1));
  REQUIRE(Reserve());
  REQUIRE(Bytes() == "BCDEFGH");
  REQUIRE(Link::ReadCommit(5));
  REQUIRE(Reserve());
  REQUIRE(Bytes() == "GH");
  REQUIRE(b == 0);
  REQUIRE(Link::ReadCommit(0));
  socket.input.append(500, 'x');
  REQUIRE(Link::ReadAvailable() == 127);
  REQUIRE(Link::Clear() == 0);
  REQUIRE_FALSE(Reserve());
  socket.input += "new";
  REQUIRE(Reserve());
  REQUIRE(Bytes() == "new");
}

TEST_CASE_METHOD(Rx, "Usbxch conserves bursts and sustained traffic", "[usbxch]") {
  for (size_t size : {65535, 65536, 131070, 131071, 500000}) {
    INFO(size);
    socket.input.clear();
    socket.offset = 0;
    std::string expected(size, 0);
    for (size_t i = 0; i < size; ++i) expected[i] = static_cast<char>(i * 31 + i / 257);
    const bool streaming = size == 500000;
    if (!streaming) {
      socket.input = expected;
      REQUIRE(Link::ReadAvailable() == 127);
      REQUIRE(socket.offset == 127);
    }
    size_t consumed = 0;
    size_t step = 0;
    while (consumed < size) {
      if (streaming) {
        const size_t start = socket.input.size();
        socket.input.append(expected, start, 1 + step * 17 % 149);
        socket.limit = 1 + step * 13 % 91;
      }
      REQUIRE(Reserve());
      const size_t count = a + b;
      REQUIRE(count <= 127);
      REQUIRE(Bytes() == expected.substr(consumed, count));
      const size_t take = std::min(count, 1 + step * 23 % 97);
      REQUIRE(Link::ReadCommit(take));
      consumed += take;
      ++step;
    }
    REQUIRE_FALSE(Reserve());
    REQUIRE(socket.offset == size);
  }
}

TEST_CASE_METHOD(Rx, "Usbxch delivers fragmented ABF frames with partial commits", "[usbxch][abf]") {
  AdvanceToWrap();
  std::array<unsigned char, 9> payload{1, 0, 2, 3, 0, 4, 5, 6, 7};
  auto encoded = payload;
  unsigned char header[ABF_HDR_SZ];
  REQUIRE(Abf_Write(header, encoded.data(), encoded.size(), AbfId_Rpc) == AbfErr_Ok);
  std::string wire(reinterpret_cast<char*>(header), sizeof(header));
  wire.append(reinterpret_cast<char*>(encoded.data()), encoded.size());
  AbfReader reader;
  Abf_InitReader(&reader);
  unsigned char buffer[ABF_MAX_PAYLOAD];
  AbfRead frame{};
  frame.bBuf = buffer;
  frame.bBufSz = sizeof(buffer);
  socket.input.append(wire, 0, 2);
  REQUIRE(Reserve());
  REQUIRE(ReadFragment(reader, frame) == AbfReadEvent_None);
  REQUIRE(Link::ReadCommit(frame.pos));
  socket.input.append(wire, 2, 5);
  REQUIRE(Reserve());
  REQUIRE(a == 2);
  REQUIRE(b == 3);
  REQUIRE(ReadFragment(reader, frame) == AbfReadEvent_None);
  REQUIRE(Link::ReadCommit(frame.pos));
  socket.input.append(wire, 7);
  socket.input += wire;
  for (int i = 0; i < 2; ++i) {
    REQUIRE(Reserve());
    REQUIRE(Bytes() == (i == 0 ? wire.substr(4) + wire : wire));
    // A nonempty CRing reservation always starts with a nonempty span.
    // Exercise the consumer with the equivalent second-only layout too.
    if (i == 1) {
      REQUIRE(b == 0);
      second = first;
      b = a;
      first = nullptr;
      a = 0;
    }
    const auto event = ReadFragment(reader, frame);
    CAPTURE(frame.err, frame.pos, i);
    REQUIRE(event == AbfReadEvent_Frame);
    REQUIRE(std::memcmp(buffer, payload.data(), payload.size()) == 0);
    REQUIRE(Link::ReadCommit(frame.pos));
  }
  REQUIRE_FALSE(Reserve());
}

#include "fd/CRing.h"
#include <catch2/catch_test_macros.hpp>
#include <cstring>

namespace {
struct Reservation {
  void* first = nullptr;
  void* second = nullptr;
  uint16_t a = 0;
  uint16_t b = 0;

  bool Write(FdCRing& ring, uint16_t count) {
    return FdCRing_WriteReserve(&ring, count, &first, &a, &second, &b);
  }
  bool Read(FdCRing& ring) {
    return FdCRing_ReadReserve(&ring, &first, &a, &second, &b);
  }
};
} // namespace

TEST_CASE("CRing keeps one byte free and clears empty read outputs", "[ring][cring]") {
  unsigned char data[5]{};
  FdCRing ring;
  FdCRing_Init(&ring, data, sizeof(data));
  REQUIRE(ring.buffer == data);
  REQUIRE(ring.capacity == sizeof(data));
  REQUIRE(FdCRing_Size(&ring) == 0);
  REQUIRE(FdCRing_Free(&ring) == 4);

  Reservation block;
  REQUIRE_FALSE(block.Write(ring, 5));
  REQUIRE(block.Write(ring, 4));
  REQUIRE(block.first == data);
  REQUIRE(block.a == 4);
  REQUIRE(block.second == nullptr);
  REQUIRE(block.b == 0);
  std::memcpy(block.first, "abcd", 4);
  REQUIRE(FdCRing_Size(&ring) == 0);
  FdCRing_WriteCommit(&ring, 4);
  REQUIRE(FdCRing_Free(&ring) == 0);
  REQUIRE_FALSE(block.Write(ring, 1));
  REQUIRE(FdCRing_Size(&ring) == 4);

  REQUIRE(block.Read(ring));
  REQUIRE(block.a == 4);
  REQUIRE(std::memcmp(block.first, "abcd", 4) == 0);
  REQUIRE(block.second == nullptr);
  REQUIRE(block.b == 0);
  REQUIRE(FdCRing_Free(&ring) == 0);
  FdCRing_ReadCommit(&ring, 4);
  REQUIRE_FALSE(block.Read(ring));
  REQUIRE(block.first == nullptr);
  REQUIRE(block.a == 0);
  REQUIRE(block.second == nullptr);
  REQUIRE(block.b == 0);
  REQUIRE(FdCRing_Free(&ring) == 4);
}

TEST_CASE("CRing preserves FIFO order across split reservations and partial commits", "[ring][cring]") {
  unsigned char data[7]{};
  FdCRing ring;
  FdCRing_Init(&ring, data, sizeof(data));
  Reservation block;
  REQUIRE(block.Write(ring, 5));
  std::memcpy(block.first, "abcde", 5);
  FdCRing_WriteCommit(&ring, 5);
  FdCRing_ReadCommit(&ring, 4);

  REQUIRE(block.Write(ring, 5));
  REQUIRE(block.first == data + 5);
  REQUIRE(block.a == 2);
  REQUIRE(block.second == data);
  REQUIRE(block.b == 3);
  std::memcpy(block.first, "fg", 2);
  std::memcpy(block.second, "hij", 3);
  REQUIRE(FdCRing_Size(&ring) == 1);
  FdCRing_WriteCommit(&ring, 4); // Leave 'j' unpublished.
  REQUIRE(FdAtomicU16_Load(&ring.head) == 2);
  REQUIRE(FdCRing_Free(&ring) == 1);
  REQUIRE(block.Write(ring, 1));
  REQUIRE(block.first == data + 2);
  REQUIRE(block.a == 1);
  REQUIRE(block.second == nullptr);

  REQUIRE(block.Read(ring));
  REQUIRE(block.first == data + 4);
  REQUIRE(block.a == 3);
  REQUIRE(block.second == data);
  REQUIRE(block.b == 2);
  REQUIRE(std::memcmp(block.first, "efg", 3) == 0);
  REQUIRE(std::memcmp(block.second, "hi", 2) == 0);
  REQUIRE(FdCRing_Size(&ring) == 5);
  FdCRing_ReadCommit(&ring, 4);
  REQUIRE(FdAtomicU16_Load(&ring.tail) == 1);
  REQUIRE(block.Read(ring));
  REQUIRE(block.a == 1);
  REQUIRE(*static_cast<unsigned char*>(block.first) == 'i');
  REQUIRE(block.second == nullptr);
  REQUIRE(block.b == 0);
  FdCRing_ReadCommit(&ring, 1);
  REQUIRE(FdCRing_Size(&ring) == 0);
  REQUIRE(FdCRing_Free(&ring) == 6);
}

TEST_CASE("CRing wraps exactly at the storage boundary and resets on init", "[ring][cring]") {
  unsigned char data[2]{};
  FdCRing ring;
  FdCRing_Init(&ring, data, sizeof(data));
  Reservation block;
  for (unsigned i = 0; i < 4; ++i) {
    REQUIRE(block.Write(ring, 1));
    REQUIRE(block.first == data + i % 2);
    REQUIRE(block.a == 1);
    REQUIRE(block.b == 0);
    FdCRing_WriteCommit(&ring, 1);
    REQUIRE(FdAtomicU16_Load(&ring.head) == (i + 1) % 2);
    REQUIRE(block.Read(ring));
    REQUIRE(block.first == data + i % 2);
    FdCRing_ReadCommit(&ring, 1);
    REQUIRE(FdAtomicU16_Load(&ring.tail) == FdAtomicU16_Load(&ring.head));
  }
  FdCRing_WriteCommit(&ring, 1);
  unsigned char replacement[300]{};
  FdCRing_Init(&ring, replacement, sizeof(replacement));
  REQUIRE(FdAtomicU16_Load(&ring.head) == 0);
  REQUIRE(FdAtomicU16_Load(&ring.tail) == 0);
  REQUIRE(block.Write(ring, 299));
  REQUIRE(block.first == replacement);
  REQUIRE(block.a == 299);
}

TEST_CASE("CRing wraps both cursors at maximum capacity before narrowing", "[ring][cring]") {
  unsigned char storage[UINT16_MAX];
  FdCRing ring;
  FdCRing_Init(&ring, storage, sizeof(storage));
  Reservation spans;
  REQUIRE(spans.Write(ring, 65530));
  FdCRing_WriteCommit(&ring, 65530);
  FdCRing_ReadCommit(&ring, 65530);
  REQUIRE(spans.Write(ring, 65534));
  REQUIRE(spans.a == 5);
  REQUIRE(spans.b == 65529);
  FdCRing_WriteCommit(&ring, 65534);
  REQUIRE(FdCRing_Free(&ring) == 0);
  REQUIRE(spans.Read(ring));
  REQUIRE(spans.a == 5);
  REQUIRE(spans.b == 65529);
  FdCRing_ReadCommit(&ring, 65534);
  REQUIRE(FdCRing_Size(&ring) == 0);
  REQUIRE(spans.Write(ring, 1));
  REQUIRE(spans.first == storage + 65529);
}

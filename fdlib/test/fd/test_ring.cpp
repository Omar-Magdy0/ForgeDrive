#include "fd/Ring.h"
#include <catch2/catch_test_macros.hpp>
#include <thread>
#include <type_traits>

#if defined(__unix__)
#include <csignal>
#include <sys/wait.h>
#include <unistd.h>
#endif

using Fd::Ring;
using Fd::RingFast;

static_assert(!RingFast<int>::ValidSize(0));
static_assert(!RingFast<int>::ValidSize(6));
static_assert(RingFast<int>::ValidSize(8));
static_assert(!Ring<int>::ValidSize(1));
static_assert(!std::is_copy_constructible_v<Ring<int, 5>>);
static_assert(!std::is_move_constructible_v<RingFast<int, 8>>);
static_assert(!std::is_copy_assignable_v<Ring<int>>);
static_assert(!std::is_move_assignable_v<RingFast<int>>);

namespace {
template <bool Fast> void Exercise(Fd::BasicRing<int, Fast>& ring, size_t slots) {
  REQUIRE(ring.Capacity() == slots - 1);
  REQUIRE(ring.Empty());
  int value{};
  REQUIRE_FALSE(ring.Pop(value));
  for (size_t i = 0; i < slots - 1; ++i) REQUIRE(ring.Push(int(i)));
  REQUIRE(ring.Full());
  REQUIRE(ring.Free() == 0);
  REQUIRE_FALSE(ring.Push(99));
  REQUIRE(ring.Peek(value));
  REQUIRE(value == 0);
  REQUIRE_FALSE(ring.Advance(slots));
  REQUIRE(ring.Advance(slots - 1));

  // Both cursors now point to the last slot.
  int *first = nullptr, *second = nullptr;
  size_t a{}, b{};
  REQUIRE(ring.WriteReserve(4, &first, &a, &second, &b));
  REQUIRE(a == 1);
  REQUIRE(b == 3);
  first[0] = 10;
  second[0] = 11;
  second[1] = 12;
  REQUIRE(ring.Empty());
  REQUIRE_FALSE(ring.Peek(value, slots - 1));
  REQUIRE_FALSE(ring.Peek(value, 0));
  ring.WriteCommit(3);
  REQUIRE(ring.Peek(value, 0));
  REQUIRE(value == 11);
  REQUIRE_FALSE(ring.Peek(value, 2));
  REQUIRE(ring.Head() == 2);
  REQUIRE(ring.Size() == 3);
  size_t distance{};
  REQUIRE(ring.DistanceFromTail(0, distance));
  REQUIRE(distance == 1);
  REQUIRE_FALSE(ring.DistanceFromTail(2, distance));
  REQUIRE_FALSE(ring.DistanceFromTail(slots, distance));
  REQUIRE_FALSE(ring.WriteReserve(slots - 3, &first, &a, &second, &b));
  REQUIRE(first == nullptr);
  REQUIRE(second == nullptr);
  REQUIRE(a + b == 0);

  REQUIRE(ring.ReadReserve(&first, &a, &second, &b));
  REQUIRE(a == 1);
  REQUIRE(b == 2);
  REQUIRE(first[0] == 10);
  REQUIRE(second[0] == 11);
  REQUIRE(ring.Tail() == slots - 1);
  ring.ReadCommit(2);
  REQUIRE(ring.Pop(value));
  REQUIRE(value == 12);
  REQUIRE_FALSE(ring.ReadReserve(&first, &a, &second, &b));
  REQUIRE(first == nullptr);
  REQUIRE(second == nullptr);
  REQUIRE(a + b == 0);
  REQUIRE(ring.WriteReserve(1, &first, &a, &second, &b));
  REQUIRE(a == 1);
  REQUIRE(second == nullptr);
  REQUIRE(b == 0);
  ring.PushFast(42);
  REQUIRE(ring.ReadReserve(&first, &a, &second, &b));
  REQUIRE(a == 1);
  REQUIRE(first[0] == 42);
  REQUIRE(second == nullptr);
  REQUIRE(b == 0);
  ring.Clear();
  REQUIRE(ring.Empty());
  REQUIRE(ring.Head() == 0);
  REQUIRE(ring.Tail() == 0);
}
} // namespace

TEST_CASE("Ring consumers accept owned and borrowed storage", "[ring]") {
  Ring<int, 5> owned;
  RingFast<int, 8> fast;
  Exercise(owned, 5);
  Exercise(fast, 8);

  int data[10]{};
  Ring<int> external{etl::span<int>(data, 7)};
  Exercise(external, 7);
  REQUIRE(data[6] == 10);
  RingFast<int> externalFast{etl::span<int>(data, 8)};
  Exercise(externalFast, 8);
  REQUIRE(data[7] == 10);
}

TEST_CASE("Fixed spans and pointer constructors preserve single-slot wrapping", "[ring]") {
  int data[4]{};
  RingFast<int> fixed{etl::span<int, 4>(data)};
  RingFast<int, 4> owned;
  int other[4]{};
  RingFast<int> legacy(other, 4);
  auto cycle = [](RingFast<int>& ring) {
    for (int i = 0; i < 12; ++i) {
      REQUIRE(ring.Push(i));
      int value{};
      REQUIRE(ring.Pop(value));
      REQUIRE(value == i);
    }
    REQUIRE(ring.Head() == 0);
  };
  cycle(owned);
  cycle(fixed);
  cycle(legacy);
  REQUIRE(data[3] == 11);
  REQUIRE(other[3] == 11);
  RingFast<int, 1> minimum;
  REQUIRE(minimum.Capacity() == 0);
  REQUIRE_FALSE(minimum.Push(1));
}

TEST_CASE("Fast indices retain the full runtime storage range", "[ring]") {
  static unsigned char data[131072]{};
  RingFast<unsigned char> ring(data, sizeof(data));
  ring.WriteCommit(65535);
  REQUIRE(ring.Push(19));
  REQUIRE(ring.Push(20));
  REQUIRE(ring.Advance(65536));
  unsigned char value{};
  REQUIRE(ring.Peek(value, 65536));
  REQUIRE(value == 20);
  REQUIRE(ring.Pop(value));
  REQUIRE(ring.Empty());
}

#if defined(__unix__)
TEST_CASE("Invalid dynamic fast storage fails during construction", "[ring]") {
  for (size_t slots : {0u, 6u}) {
    const pid_t child = fork();
    REQUIRE(child >= 0);
    if (child == 0) {
      std::signal(SIGABRT, SIG_DFL);
      int data[6]{};
      RingFast<int> ring{etl::span<int>(data, slots)};
      _exit(0);
    }
    int status;
    REQUIRE(waitpid(child, &status, 0) == child);
    REQUIRE(WIFSIGNALED(status));
    REQUIRE(WTERMSIG(status) == SIGABRT);
  }
}
#endif

TEST_CASE("Ring preserves FIFO order across concurrent wraps", "[ring]") {
  RingFast<int, 8> ring;
  constexpr int count = 50000;
  std::thread producer([&] {
    for (int i = 0; i < count; ++i)
      while (!ring.Push(i)) std::this_thread::yield();
  });

  bool ordered = true;
  for (int i = 0; i < count; ++i) {
    int value;
    while (!ring.Pop(value)) std::this_thread::yield();
    if (value != i) ordered = false;
  }
  producer.join();
  REQUIRE(ordered);
  REQUIRE(ring.Empty());
}

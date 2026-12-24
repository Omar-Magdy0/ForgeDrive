#include "Drv.h"
#include "fd/Atomic.h"
#include <catch2/catch_test_macros.hpp>

extern "C" int test_c_atomics(void);
extern "C" void test_c_tick(uint32_t elapsed_ms);

extern "C" uint32_t test_c_increment(FdAtomicU32* counter);

static unsigned entries;
static FdDrvAtomicState depth;
static bool restored;

FdDrvAtomicState FdDrv_AtomicStart(void) {
  ++entries;
  return depth++;
}

void FdDrv_AtomicEnd(FdDrvAtomicState state) {
  restored = restored && depth == state + 1;
  depth = state;
}

TEST_CASE("C atomics and C++ guards restore the previous driver state") {
  restored = true;
  {
    Fd::AtomicGuard guard;
    REQUIRE(depth == 1);
    REQUIRE(test_c_atomics() == 0);
    REQUIRE(depth == 1);
    Fd::AtomicFallback<int> value(1);
    REQUIRE(value.exchange(2) == 1);
    REQUIRE(value.load() == 2);
    REQUIRE(depth == 1);
  }
  REQUIRE(restored);
  REQUIRE(depth == 0);
}

TEST_CASE("C and C++ share atomic storage and use the selected backend") {
  FdAtomicU32 counter = {7};
  entries = 0;
  REQUIRE(test_c_increment(&counter) == 7);
  REQUIRE(FdAtomicU32_Load(&counter) == 8);
  REQUIRE(entries == (FD_ATOMIC_IS_LOCK_FREE(FdAtomicU32) ? 0 : 2));
}

TEST_CASE("C tick updates share the C++ clock with native or guarded atomics") {
  restored = true;
  entries = 0;
  FdDrv_TickInit();
  test_c_tick(UINT32_MAX);
  FdDrv_IncTick(3);
  FdDrv_TickDeinit();
  test_c_tick(10);
  REQUIRE(FdDrv_TickMs() == 2);
  REQUIRE(restored);
  REQUIRE(depth == 0);
  if (FD_ATOMIC_IS_LOCK_FREE(FdAtomicU32) && FD_ATOMIC_IS_LOCK_FREE(FdAtomicBool)) {
    REQUIRE(entries == 0);
  } else {
    REQUIRE(entries > 0);
  }
}

TEST_CASE("Fallback read-modify-write operations each use one guard") {
  Fd::AtomicFallback<uint32_t> bits(3);
  restored = true;
  entries = 0;
  REQUIRE_FALSE(bits.is_lock_free());
  REQUIRE(bits.fetch_or(4) == 3);
  REQUIRE(bits.fetch_and(6) == 7);
  REQUIRE(bits.fetch_xor(2) == 6);
  REQUIRE(bits.fetch_add(5) == 4);
  REQUIRE(bits.fetch_sub(2) == 9);
  uint32_t expected = 0;
  REQUIRE_FALSE(bits.compare_exchange_strong(expected, 42));
  REQUIRE(expected == 7);
  REQUIRE(bits.compare_exchange_weak(expected, 42));
  REQUIRE(bits.load() == 42);
  REQUIRE(entries == 8);
  REQUIRE(restored);
  REQUIRE(depth == 0);
}

TEST_CASE("Fallback arithmetic wraps signed counters and scales pointer offsets") {
  Fd::AtomicFallback<int32_t> count(INT32_MAX);
  REQUIRE(count.fetch_add(1) == INT32_MAX);
  REQUIRE(count.fetch_sub(1) == INT32_MIN);
  REQUIRE(count.load() == INT32_MAX);
  int items[3] = {};
  Fd::AtomicFallback<int*> cursor(items);
  REQUIRE(cursor.fetch_add(2) == items);
  REQUIRE(cursor.fetch_sub(1) == items + 2);
  REQUIRE(cursor.load() == items + 1);
}

#if FD_HAS_STD_ATOMIC
TEST_CASE("Fallback supports explicit memory orders and both compare-exchange forms") {
  Fd::AtomicFallback<uint32_t> count;
  count.store(1, std::memory_order_release);
  REQUIRE(count.load(std::memory_order_acquire) == 1);
  REQUIRE(count.exchange(2, std::memory_order_acq_rel) == 1);
  REQUIRE(count.fetch_add(1, std::memory_order_relaxed) == 2);
  uint32_t expected = 2;
  REQUIRE_FALSE(count.compare_exchange_weak(expected, 9, std::memory_order_acq_rel, std::memory_order_acquire));
  REQUIRE(expected == 3);
  REQUIRE(count.compare_exchange_strong(expected, 9, std::memory_order_release));
  REQUIRE(count.load() == 9);
}
#else
static_assert(std::is_same_v<Fd::Atomic<uint32_t>, Fd::AtomicFallback<uint32_t>>);
#endif

TEST_CASE("Fallback compare-exchange distinguishes signed zero") {
  Fd::AtomicFallback<float> value(-0.0f);
  float expected = 0.0f;
  REQUIRE_FALSE(value.compare_exchange_strong(expected, 1.0f));
  REQUIRE(value.compare_exchange_strong(expected, 1.0f));
}

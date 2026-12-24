#include "fd/Atomic.h"
#include "Drv.h"

FdDrv DRV;

void test_c_tick(uint32_t elapsed_ms) {
  FdDrv_IncTick(elapsed_ms);
}

#define CHECK_C(expr) do { if (!(expr)) return __LINE__; } while (0)

static int test_bits(void);

int test_c_atomics(void) {
  FdAtomicBool flag = {false};
  FdAtomicU8 byte = {UINT8_MAX};
  FdAtomicU16 word = {0};
  FdAtomicU64 wide = {UINT64_MAX};

  CHECK_C(!FdAtomicBool_Exchange(&flag, true));
  CHECK_C(FdAtomicBool_Load(&flag));
  CHECK_C(FdAtomicU8_FetchAdd(&byte, 1) == UINT8_MAX);
  CHECK_C(FdAtomicU8_Load(&byte) == 0);
  CHECK_C(FdAtomicU16_FetchSub(&word, 1) == 0);
  CHECK_C(FdAtomicU16_Load(&word) == UINT16_MAX);
  CHECK_C(FdAtomicU64_Exchange(&wide, 42) == UINT64_MAX);
  CHECK_C(FdAtomicU64_Load(&wide) == 42);

  FdAtomicGuard outer = FdAtomicGuard_Begin();
  int result = test_bits();
  FdAtomicGuard_End(outer);
  return result;
}

static int test_bits(void) {
  volatile FdAtomicU32 bits = {0};
  FdAtomicU32_Store(&bits, 3);
  CHECK_C(FdAtomicU32_FetchOr(&bits, 4) == 3);
  CHECK_C(FdAtomicU32_FetchAnd(&bits, 6) == 7);
  CHECK_C(FdAtomicU32_FetchXor(&bits, 2) == 6);
  uint32_t expected = 0;
  CHECK_C(!FdAtomicU32_CompareExchange(&bits, &expected, 9));
  CHECK_C(expected == 4);
  CHECK_C(FdAtomicU32_CompareExchange(&bits, &expected, 9));
  CHECK_C(FdAtomicU32_Load(&bits) == 9);
  return 0;
}

uint32_t test_c_increment(FdAtomicU32* counter) {
  return FdAtomicU32_FetchAdd(counter, 1);
}

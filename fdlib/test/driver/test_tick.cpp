#include "Drv.h"
#include "host/SilTick.h"
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <thread>
TEST_CASE("Host ADC reference maps 12-bit codes to volts") {
  FdDrv_Init(&DRV);
  CHECK(DRV.adcRefVlt == 3.3f);
  CHECK(DRV.adc2Vlt == 3.3f / 4095.0f);
  CHECK(FdDrv_AdcVolts(0) == 0);
  CHECK(FdDrv_AdcVolts(2048) == 2048 * (3.3f / 4095.0f));
  CHECK(FdDrv_AdcVolts(4095) == 3.3f);
}

TEST_CASE("Driver tick advances only while initialized and restarts at zero") {
  FdDrv_TickInit();
  REQUIRE(FdDrv_TickMs() == 0);
  FdDrv_IncTick(1);
  FdDrv_IncTick(1);
  REQUIRE(FdDrv_TickMs() == 2);
  FdDrv_TickDeinit();
  FdDrv_IncTick(10);
  REQUIRE(FdDrv_TickMs() == 2);
  FdDrv_TickInit();
  REQUIRE(FdDrv_TickMs() == 0);
  FdDrv_TickDeinit();
}
TEST_CASE("Driver tick accumulates elapsed milliseconds from irregular updates") {
  FdDrv_TickInit();
  FdDrv_IncTick(5);
  REQUIRE(FdDrv_TickMs() == 5);
  FdDrv_IncTick(0);
  REQUIRE(FdDrv_TickMs() == 5);
  FdDrv_IncTick(10);
  REQUIRE(FdDrv_TickMs() == 15);
  FdDrv_TickDeinit();
}
TEST_CASE("Driver tick preserves unsigned elapsed time across wrap") {
  FdDrv_TickInit();
  FdDrv_IncTick(UINT32_MAX - 2U);
  const auto start = FdDrv_TickMs();
  FdDrv_IncTick(5);
  REQUIRE(FdDrv_TickMs() == 2);
  REQUIRE(FdDrv_TickMs() - start == 5);
  FdDrv_TickDeinit();
}
TEST_CASE("A consumer thread can supply ticks while another reads them") {
  FdDrv_TickInit();
  std::thread producer([] {
    for (unsigned i = 0; i < 10000; ++i) FdDrv_IncTick(1);
  });
  bool        monotonic = true;
  uint32_t    previous  = 0;
  for (unsigned i = 0; i < 10000; ++i) {
    const auto current = FdDrv_TickMs();
    if (current < previous) monotonic = false;
    previous = current;
  }
  producer.join();
  REQUIRE(monotonic);
  REQUIRE(FdDrv_TickMs() == 10000);
  FdDrv_TickDeinit();
}
TEST_CASE("Zero delay needs no producer") {
  FdDrv_TickDeinit();
  const auto before = FdDrv_TickMs();
  FdDrv_Delay(0);
  REQUIRE(FdDrv_TickMs() == before);
}
static uint32_t DelayWithTicks(uint32_t delay_ms, uint32_t step_ms) {
  FdDrv_TickInit();
  FdDrv_IncTick(UINT32_MAX - 5000U);
  const auto        start = FdDrv_TickMs();
  std::atomic<bool> done{false};
  std::thread       producer([&] {
    while (!done.load()) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      FdDrv_IncTick(step_ms);
    }
  });
  // A wall-clock implementation would exceed the test timeout.
  FdDrv_Delay(delay_ms);
  const auto elapsed = FdDrv_TickMs() - start;
  done.store(true);
  producer.join();
  FdDrv_TickDeinit();
  return elapsed;
}
TEST_CASE("Delay counts a partial first millisecond and accepts batched ticks across wrap") {
  const auto elapsed = DelayWithTicks(10000, 2000);
  REQUIRE(elapsed >= 12000);
  REQUIRE(elapsed % 2000 == 0);
}
TEST_CASE("Maximum delay stays finite without wrapping the wait to zero") {
  static_assert(FDDRV_MAX_DELAY == UINT32_MAX);
  REQUIRE(DelayWithTicks(FDDRV_MAX_DELAY, FDDRV_MAX_DELAY) != 0);
}
void FdDrv_OnSysTick(uint32_t elapsed_ms) { FdDrv_IncTick(elapsed_ms); }
TEST_CASE("SysTick delivers the configured interval and ignores stale events after restart") {
  SilTick::Init(SilTick::Mode::EXTERNAL);
  FdDrv_Init(&DRV);
  auto& sil = SilTick::Instance();
  REQUIRE_FALSE(FdDrv_SysTickInit(0));
  REQUIRE(FdDrv_SysTickInit(5));
  REQUIRE_FALSE(FdDrv_SysTickInit(1));
  sil.AdvanceExt(4'999'999);
  REQUIRE(FdDrv_TickMs() == 0);
  sil.AdvanceExt(1);
  REQUIRE(FdDrv_TickMs() == 5);
  sil.AdvanceExt(10'000'000);
  REQUIRE(FdDrv_TickMs() == 15);
  FdDrv_SysTickDeinit();
  sil.AdvanceExt(4'000'000);
  REQUIRE(FdDrv_SysTickInit(2));
  sil.AdvanceExt(1'000'000); // First session's pending event.
  REQUIRE(FdDrv_TickMs() == 15);
  sil.AdvanceExt(1'000'000);
  REQUIRE(FdDrv_TickMs() == 17);
  FdDrv_SysTickDeinit();
  FdDrv_SysTickDeinit();
  sil.AdvanceExt(5'000'000);
  REQUIRE(FdDrv_TickMs() == 17);
  REQUIRE(sil.Empty());
  FdDrv_TickDeinit();
}

TEST_CASE("Host distinguishes unsupported retention from unavailable fields") {
  FdCrashValue value{};
  REQUIRE(FdDrv_GetCrashField(FdCrashField_CommonStatus, &value));
  REQUIRE(value.type == FdCrashValueType_U32);
  CHECK(value.u32 == FdCrashStatus_Unavailable);
  CHECK_FALSE(FdDrv_GetCrashField(FdCrashField_CommonPc, &value));
  CHECK(value.type == FdCrashValueType_None);
  CHECK_FALSE(FdDrv_GetCrashField(FdCrashField_CommonStatus, nullptr));
}

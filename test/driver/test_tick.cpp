#include "Drv.h"
#include "host/SilTick.h"
#include <catch2/catch_test_macros.hpp>
#include <thread>
TEST_CASE("Driver tick advances only while initialized and restarts at zero") {
  FdDrv_TickInit();
  REQUIRE(FdDrv_TickMs() == 0);
  FdDrv_IncTick();
  FdDrv_IncTick();
  REQUIRE(FdDrv_TickMs() == 2);
  FdDrv_TickDeinit();
  FdDrv_IncTick();
  REQUIRE(FdDrv_TickMs() == 2);
  FdDrv_TickInit();
  REQUIRE(FdDrv_TickMs() == 0);
  FdDrv_TickDeinit();
}
TEST_CASE("Driver tick preserves unsigned elapsed time across wrap") {
  FdDrv_TickInit();
  DRV.tick_ms      = UINT32_MAX;
  const auto start = FdDrv_TickMs();
  FdDrv_IncTick();
  REQUIRE(FdDrv_TickMs() == 0);
  REQUIRE(FdDrv_TickMs() - start == 1);
  FdDrv_TickDeinit();
}
TEST_CASE("A consumer thread can supply ticks while another reads them") {
  FdDrv_TickInit();
  std::thread producer([] {
    for (unsigned i = 0; i < 10000; ++i) FdDrv_IncTick();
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
void FdDrv_OnMillisecond() { FdDrv_IncTick(); }
TEST_CASE("Host ticks follow SilTick boundaries and discard stale callbacks after restart") {
  FdDrv_Init(&DRV);
  FdDrv_TickInit();
  auto& sil = SilTick::Instance();
  REQUIRE(FdDrv_PeriodicStart());
  REQUIRE_FALSE(FdDrv_PeriodicStart());
  sil.AdvanceExt(999'999);
  REQUIRE(FdDrv_TickMs() == 0);
  sil.AdvanceExt(1);
  REQUIRE(FdDrv_TickMs() == 1);
  FdDrv_Delay(10);
  REQUIRE(FdDrv_TickMs() == 11);
  FdDrv_PeriodicStop();
  sil.AdvanceExt(500'000);
  REQUIRE(FdDrv_PeriodicStart());
  sil.AdvanceExt(500'000); // The old event is due now.
  REQUIRE(FdDrv_TickMs() == 11);
  sil.AdvanceExt(500'000);
  REQUIRE(FdDrv_TickMs() == 12);
  FdDrv_PeriodicStop();
  FdDrv_Delay(5);
  REQUIRE(FdDrv_TickMs() == 12);
  REQUIRE(sil.Empty());
  FdDrv_TickDeinit();
}

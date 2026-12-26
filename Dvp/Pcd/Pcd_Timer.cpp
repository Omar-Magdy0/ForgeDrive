#include "Dvp.h"
#include "Timer.h"
static FdAtomicU32 periods = {0};
void FdTimerInst_Event(Dut, OnPeriod)() { FdAtomicU32_FetchAdd(&periods, 1); }
void FdTimerInst_Event(Dut, OnChannel)(unsigned int) {}
void PcdInit() {
  Fd::Dut::Init(2000);
  Fd::Dut::Enable(false);
}
void PcdCommand(uint32_t) { ERR("Unknown command"); }
void PcdLoop(uint32_t idx) {
  if (!idx || idx == testIdxLast) return;
  if (idx > 1) return END();
  TEST("TimerPeriod");
  EXPECTED("periods", ">=2");
  FdAtomicU32_Store(&periods, 0);
  Fd::Dut::Enable(true);
  FdDrv_Delay(10);
  Fd::Dut::Enable(false);
  if (FdAtomicU32_Load(&periods) >= 2) OK();
  else ERR("Missing timer callbacks");
}

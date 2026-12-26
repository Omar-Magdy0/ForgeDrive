#include "Dvp.h"
#include "Timer.h"
enum : uint32_t { TimerPeriod = 1, Terminal };
static FdAtomicU32 periods = {0};
void FdTimerInst_Event(Dut, OnPeriod)() { FdAtomicU32_FetchAdd(&periods, 1); }
void FdTimerInst_Event(Dut, OnChannel)(unsigned int) {}
static uint32_t started;
static uint32_t periodsIdx;
PcdInfo PcdInit() { return {"Timer", Terminal - 1}; }
void PcdDeinit() {
  if (periodsIdx) Fd::Dut::Enable(false);
  periodsIdx = 0;
}
void PcdCommand(uint32_t) { ERR("Unknown command"); }
void PcdLoop(uint32_t idx) {
  switch (idx) {
  case TimerPeriod:
    if (TEST("TimerPeriod")) {
      Fd::Dut::Init(2000);
      FdAtomicU32_Store(&periods, 0);
      periodsIdx = EXPECTED("periods", ">=2");
      EEND();
      started    = FdDrv_TickMs();
      Fd::Dut::Enable(true);
    }
    if (periodsIdx && FdDrv_TickMs() - started >= 10) {
      Fd::Dut::Enable(false);
      REPORT(periodsIdx, FdAtomicU32_Load(&periods));
      periodsIdx = 0;
      REND();
    }
    break;
  case Terminal: END(); break;
  }
}

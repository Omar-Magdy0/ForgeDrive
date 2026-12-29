#include "Dvp.h"
#include "Timer.h"
enum : uint32_t { TimerPeriod = 1, FrequencyChange, PeriodChange, ZeroPeriod, Stop, Restart, Channels, Terminal };
static FdAtomicU32 periods = {0};
static FdAtomicU32 matches = {0}, unexpected = {0};
static uint32_t    matchIdx, unexpectedIdx, setupIdx, setupErrors;
static uint32_t    started, frequencyIdx, quietIdx, activeStep, rejectionIdx, rejectionResult;
static bool        enabled;
void               FdTimerInst_Event(Dut, OnPeriod)() { FdAtomicU32_FetchAdd(&periods, 1); }
void               FdTimerInst_Event(Dut, OnChannel)(unsigned int channel) {
  FdAtomicU32_FetchAdd(channel == 3 ? &matches : &unexpected, 1);
}
PcdInfo            PcdInit() { return {"Timer", Terminal - 1}; }
void               PcdCommand(uint32_t) { ERR("Unknown command"); }
void               PcdDeinit() {
  if (enabled) Fd::Dut::Enable(false);
  if (activeStep == Channels) Fd::Dut::Channel(1, false);
  enabled      = false;
  frequencyIdx = 0;
}
static void Start(uint32_t rate, bool stopping) {
  frequencyIdx = EXPECTED("frequency_hz", rate, uint32_t(rate / 20));
  if (testIdx == ZeroPeriod) rejectionIdx = EXPECTED("rejection_errors", uint32_t(0));
  if (stopping) quietIdx = EXPECTED("after_stop", uint32_t(0), int32_t(1));
  EEND();
  activeStep = testIdx;
  Fd::AtomicGuard guard;
  FdAtomicU32_Store(&periods, 0);
  started = FdDrv_TickMs();
  if (!enabled) {
    Fd::Dut::Enable(true);
    enabled = true;
  }
}
void PcdLoop(uint32_t idx) {
  if (frequencyIdx && activeStep != idx) PcdDeinit();
  switch (idx) {
  case TimerPeriod:
    if (TEST("TimerPeriod")) {
      PcdDeinit();
      Fd::Dut::Init(2000);
      Start(2000, false);
    }
    break;
  case FrequencyChange:
    if (TEST("FrequencyChange")) {
      Fd::Dut::Frequency(1000);
      Start(1000, false);
    }
    break;
  case PeriodChange:
    if (TEST("PeriodChange")) {
      Fd::Dut::PeriodNs(2000000);
      Start(500, false);
    }
    break;
  case ZeroPeriod:
    if (TEST("ZeroPeriod")) {
      rejectionResult = 0;
      rejectionResult += Fd::Dut::Init(0) != FdTimer_InvalidArgument;
      rejectionResult += Fd::Dut::Frequency(0) != FdTimer_InvalidArgument;
      rejectionResult += Fd::Dut::PeriodNs(0) != FdTimer_InvalidArgument;
      rejectionResult += Fd::Dut::Init(1000000001U) != FdTimer_OutOfRange;
      rejectionResult += Fd::Dut::Frequency(1000000001U) != FdTimer_OutOfRange;
      rejectionResult += Fd::Dut::PeriodNs(1000000001U) != FdTimer_OutOfRange;
      Start(500, false);
    }
    break;
  case Stop:
    if (TEST("Stop")) Start(500, true);
    break;
  case Restart:
    if (TEST("Restart")) Start(500, false);
    break;
  case Channels:
    if (TEST("Channels")) {
      PcdDeinit();
      setupIdx = EXPECTED("setup_errors", uint32_t(0));
      matchIdx = EXPECTED("compare_hz", uint32_t(500), uint32_t(25));
      unexpectedIdx = EXPECTED("other_channels", uint32_t(0));
      Fd::AtomicGuard guard;
      uint32_t reload = 0, compare = 0;
      setupErrors = Fd::Dut::Init(500) != FdTimer_Ok;
      setupErrors += Fd::Dut::Reload(&reload) != FdTimer_Ok;
      setupErrors += Fd::Dut::SetCompare(1, reload / 4) != FdTimer_Ok;
      setupErrors += Fd::Dut::SetCompare(1, reload / 2) != FdTimer_Ok;
      setupErrors += Fd::Dut::Compare(1, &compare) != FdTimer_Ok || compare != reload / 2;
      setupErrors += Fd::Dut::SetCompare(3, reload / 2) != FdTimer_Ok;
      setupErrors += Fd::Dut::ChannelEvent(1, false) != FdTimer_Ok;
      setupErrors += Fd::Dut::ChannelEvent(2, false) != FdTimer_Ok;
      setupErrors += Fd::Dut::ChannelEvent(3, true) != FdTimer_Ok;
      FdAtomicU32_Store(&matches, 0);
      FdAtomicU32_Store(&unexpected, 0);
      Start(500, false);
    }
    break;
  case Terminal: return END();
  }
  if (!frequencyIdx) return;
  uint32_t elapsed, count;
  {
    Fd::AtomicGuard guard;
    elapsed = FdDrv_TickMs() - started;
    if (elapsed < 100) return;
    count = FdAtomicU32_Load(&periods);
  }
  if (idx == Stop && !enabled) {
    REPORT(quietIdx, count);
  } else {
    if (idx == Stop || idx == Restart || idx == Channels) {
      Fd::Dut::Enable(false);
      enabled = false;
    }
    REPORT(frequencyIdx, count * 1000U / elapsed);
    if (idx == Channels) {
      Fd::Dut::Channel(1, false);
      REPORT(setupIdx, setupErrors);
      REPORT(matchIdx, FdAtomicU32_Load(&matches) * 1000U / elapsed);
      REPORT(unexpectedIdx, FdAtomicU32_Load(&unexpected));
    }
    if (idx == ZeroPeriod) REPORT(rejectionIdx, rejectionResult);
    if (idx == Stop) {
      FdAtomicU32_Store(&periods, 0);
      started = FdDrv_TickMs();
      return;
    }
  }
  frequencyIdx = 0;
  REND();
}

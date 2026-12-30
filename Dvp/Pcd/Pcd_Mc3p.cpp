#include "Dvp.h"
#include "Mc3p.h"

// Platforms can override these defaults. Unreported observations come from the bench.
__attribute__((weak)) void PcdCommand(uint32_t) { ERR("Unknown command"); }
__attribute__((weak)) void ResetMock() {}
__attribute__((weak)) void ReportPwm() {}
__attribute__((weak)) void ReportOutputs(uint32_t, const FdMc3pPhaseState*, int16_t, int16_t, int16_t) {}

enum : uint32_t {
  VoltageScale = 1,
  CurrentScale,
  Initialize,
  PhaseDuty,
  Trap1,
  Trap2,
  Trap3,
  Trap4,
  Trap5,
  Trap6,
  InvalidTrap,
  Svm1,
  Svm2,
  Svm3,
  Svm4,
  Svm5,
  Svm6,
  ZeroVector,
  Float,
  InitialPwm,
  SwFault,
  Reconfigure,
  ReconfiguredPwm,
  Compensation,
  Background,
  Calibration,
  Terminal
};
static FdAtomicU32 syncScans{}, bgScans{};
static bool        initialized, positiveScan;
static uint32_t    started, pending;
static auto&       handle = Fd::Dut::Handle();
void               FdMc3pInst_Event(Dut, OnSyncScan)() { FdAtomicU32_FetchAdd(&syncScans, 1); }
void               FdMc3pInst_Event(Dut, OnBgScan)() { FdAtomicU32_FetchAdd(&bgScans, 1); }
PcdInfo            PcdInit() {
  FdAtomicU32_Store(&syncScans, 0);
  FdAtomicU32_Store(&bgScans, 0);
  return {"Mc3p", Terminal - 1};
}
void PcdDeinit() {
  if (initialized) Fd::Dut::WriteFloat();
  ResetMock();
  initialized = false;
  pending     = 0;
}
static void CheckScale(FdMc3pSync channel) {
  const auto gain   = EXPECTED("gain", 1.0f, 0.0003f);
  const auto offset = EXPECTED("offset", 0.5f, 0.0005f);
  EEND();
  int16_t scale[2];
  Fd::Dut::ScaleCompute(channel, 1.0f, 0.5f, scale);
  Fd::Dut::ScaleSet(channel, scale);
  float actualGain, actualOffset;
  Fd::Dut::ScaleGet(channel, &actualGain, &actualOffset);
  REPORT(gain, actualGain);
  REPORT(offset, actualOffset);
  if (FdAtomicU32_Load(&syncScans) || FdAtomicU32_Load(&bgScans)) ERR("Unexpected scan");
  else REND();
}
static void StartScan(uint32_t idx) {
  pending = idx;
  started = FdDrv_TickMs();
  FdAtomicU32_Store(&syncScans, 0);
}
static void CheckInit() {
  EXPECTED("minDuty", int32_t(4095));
  EXPECTED("maxDuty", int32_t(28671));
  EXPECTED("mode", int32_t(FdMc3pMode_None));
  EXPECTED("sector", int32_t(FdMc3pSector_Float));
  EXPECTED("sync", ">=1");
  EEND();
  // Unity counts-to-Q15 coefficients isolate channel routing from gain rounding.
  for (unsigned i = 0; i < FDMC3P_SYNC_CHANNELS_MAX; ++i) {
    const int16_t scale[] = {4096, int16_t(i >= FdMc3pSync_CsU ? 2048 : 0)};
    Fd::Dut::ScaleSet(static_cast<FdMc3pSync>(i), scale);
  }
  handle.config = {10000, 1000, 0.875f, 0.125f, 0.1f, false, false};
  Fd::Dut::Init();
  initialized = true;
  REPORT(1, int32_t(handle.minDuty));
  REPORT(2, int32_t(handle.maxDuty));
  REPORT(3, int32_t(handle.mode));
  REPORT(4, int32_t(handle.sectorLast));
  StartScan(Initialize);
}
static void CheckTrap(unsigned index) {
  constexpr const char* names[] = {"Trap1", "Trap2", "Trap3", "Trap4", "Trap5", "Trap6"};
  if (!TEST(names[index])) return;
  constexpr auto             comp        = FdMc3pPhaseState_Comp;
  constexpr auto             low         = FdMc3pPhaseState_LOn;
  constexpr auto             off         = FdMc3pPhaseState_Float;
  constexpr FdMc3pPhaseState phases[][3] = {{comp, low, off}, {comp, off, low}, {off, comp, low}, {low, comp, off}, {low, off, comp}, {off, low, comp}};
  constexpr int              bemf[]      = {1536, 1024, 512, 1536, 1024, 512};
  constexpr int              current[]   = {256, 128, 128, -256, -256, -128};
  const auto                 sector      = static_cast<FdMc3pSector>(FdMc3pSector_Trap1 + index);
  EXPECTED("sector", int32_t(sector));
  EXPECTED("mode", int32_t(FdMc3pMode_Trap));
  EXPECTED("outputs", int32_t(1));
  EXPECTED("bus", int32_t(2048));
  EXPECTED("bemf", int32_t(bemf[index]));
  EXPECTED("current", int32_t(current[index]));
  EEND();
  Fd::Dut::WriteTrap(sector, 12000);
  REPORT(1, int32_t(handle.sectorLast));
  REPORT(2, int32_t(handle.mode));
  ReportOutputs(3, phases[index], 12000, 12000, 12000);
  StartScan(Trap1 + index);
}
static void CheckSvm(unsigned index) {
  constexpr const char* names[] = {"Svm1", "Svm2", "Svm3", "Svm4", "Svm5", "Svm6"};
  if (!TEST(names[index])) return;
  constexpr int16_t          alpha[]     = {8192, 4096, -4096, -8192, -4096, 4096};
  constexpr int16_t          beta[]      = {0, 8192, 8192, 0, -8192, -8192};
  constexpr auto             comp        = FdMc3pPhaseState_Comp;
  constexpr FdMc3pPhaseState states[]    = {comp, comp, comp};
  constexpr int16_t          duties[][3] = {{22527, 10239, 10239}, {22528, 23478, 9289}, {10240, 23478, 9289},
                                            {10239, 22527, 22527}, {10240, 9289, 23478}, {22528, 9289, 23478}};
  EXPECTED("sector", int32_t(FdMc3pSector_Svm1 + index));
  EXPECTED("mode", int32_t(FdMc3pMode_Svm));
  EXPECTED("outputs", int32_t(1));
  EXPECTED("bus", int32_t(2048));
  EXPECTED("cu", int32_t(256));
  EXPECTED("cv", int32_t(-128));
  EXPECTED("cw", int32_t(-128));
  EEND();
  Fd::Dut::WriteSvm(alpha[index], beta[index]);
  REPORT(1, int32_t(handle.sectorLast));
  REPORT(2, int32_t(handle.mode));
  ReportOutputs(3, states, duties[index][0], duties[index][1], duties[index][2]);
  StartScan(Svm1 + index);
}
static void CheckPwm(uint32_t idx) {
  const bool initial = idx == InitialPwm;
  const int32_t frequency = initial ? 10000 : 20000;
  EXPECTED("frequency_hz", frequency, int32_t(frequency / 100));
  EXPECTED("duty_u_pct", int32_t(initial ? 25 : 75), int32_t(1));
  EXPECTED("duty_v_pct", int32_t(50), int32_t(1));
  EXPECTED("duty_w_pct", int32_t(initial ? 75 : 25), int32_t(1));
  EEND();
  constexpr auto pwm = FdMc3pPhaseState_HPwm;
  Fd::Dut::WritePhaseState(pwm, pwm, pwm);
  Fd::Dut::WritePhaseDuty(initial ? 8192 : 24576, 16384, initial ? 24576 : 8192);
  StartScan(idx);
}
static void FinishScan() {
  const auto count = FdAtomicU32_Load(pending == Background ? &bgScans : &syncScans);
  if (!count) {
    if (FdDrv_TickMs() - started >= 100) {
      pending = 0;
      ERR("Scan timeout");
    }
    return;
  }
  if (pending == Initialize) REPORT(5, count);
  else if (pending == InitialPwm || pending == ReconfiguredPwm) ReportPwm();
  else if (pending == Background) {
    REPORT(1, count);
    REPORT(2, int32_t(handle.bgData[0]));
    REPORT(3, int32_t(handle.bgData[1]));
  } else if (pending == Compensation) {
    FdMc3pTrapData scan{};
    Fd::Dut::ReadSync(&scan);
    Fd::Dut::WriteTrap(handle.sectorLast, 12000);
    if (positiveScan) {
      REPORT(1, int32_t(handle.dutyU));
      positiveScan = false;
      Fd::Dut::WriteTrap(FdMc3pSector_Trap6, 12000);
      return StartScan(Compensation);
    }
    REPORT(2, int32_t(handle.dutyU));
  } else if (pending >= Trap1 && pending <= Trap6) {
    FdMc3pTrapData scan{};
    Fd::Dut::ReadSync(&scan);
    REPORT(4, int32_t(scan.vBus_Q15));
    REPORT(5, int32_t(scan.vBemf_Q15));
    REPORT(6, int32_t(scan.cBus_Q15));
  } else {
    FdMc3pSvmData scan{};
    Fd::Dut::ReadSync(&scan);
    REPORT(4, int32_t(scan.vBus_Q15));
    REPORT(5, int32_t(scan.cU_Q15));
    REPORT(6, int32_t(scan.cV_Q15));
    REPORT(7, int32_t(scan.cW_Q15));
  }
  pending = 0;
  REND();
}
void PcdLoop(uint32_t idx) {
  if (pending && pending != idx) pending = 0;
  if (idx > Initialize && idx < Terminal && !initialized) {
    if (TEST("Uninitialized")) ERR("Initialize first");
    return;
  }
  switch (idx) {
  case VoltageScale:
    if (TEST("VoltageScale")) CheckScale(FdMc3pSync_VsBus);
    break;
  case CurrentScale:
    if (TEST("CurrentScale")) CheckScale(FdMc3pSync_CsBus);
    break;
  case Initialize:
    if (TEST("Initialize")) CheckInit();
    break;
  case PhaseDuty:
    if (TEST("PhaseDuty")) {
      const FdMc3pPhaseState states[] = {FdMc3pPhaseState_HPwm, FdMc3pPhaseState_LPwm, FdMc3pPhaseState_HOn};
      EXPECTED("outputs", int32_t(1));
      EEND();
      Fd::Dut::WritePhaseState(states[0], states[1], states[2]);
      Fd::Dut::WritePhaseDuty(-1, 16000, INT16_MAX);
      ReportOutputs(1, states, 4095, 16000, 28671);
      REND();
    }
    break;
  case Trap1:
  case Trap2:
  case Trap3:
  case Trap4:
  case Trap5:
  case Trap6: CheckTrap(idx - Trap1); break;
  case InvalidTrap:
    if (TEST("InvalidTrap")) {
      EXPECTED("sector", int32_t(FdMc3pSector_Trap6));
      EXPECTED("duty", int32_t(12000));
      EEND();
      Fd::Dut::WriteTrap(FdMc3pSector_Svm1, 100);
      Fd::Dut::WriteTrap(FdMc3pSector_Float, 100);
      REPORT(1, int32_t(handle.sectorLast));
      REPORT(2, int32_t(handle.dutyU));
      REND();
    }
    break;
  case Svm1:
  case Svm2:
  case Svm3:
  case Svm4:
  case Svm5:
  case Svm6: CheckSvm(idx - Svm1); break;
  case ZeroVector:
    if (TEST("ZeroVector")) {
      EXPECTED("sector", int32_t(FdMc3pSector_Float));
      EXPECTED("midpoint", int32_t(16383));
      EEND();
      Fd::Dut::WriteSvm(0, 0);
      REPORT(1, int32_t(handle.sectorLast));
      REPORT(2, int32_t(handle.dutyU));
      REND();
    }
    break;
  case Float:
    if (TEST("Float")) {
      const FdMc3pPhaseState states[3]{};
      EXPECTED("mode", int32_t(FdMc3pMode_None));
      EXPECTED("outputs", int32_t(1));
      EEND();
      Fd::Dut::WriteFloat();
      REPORT(1, int32_t(handle.mode));
      ReportOutputs(2, states, 4095, 4095, 4095);
      REND();
    }
    break;
  case InitialPwm:
    if (TEST("InitialPwm")) CheckPwm(idx);
    break;
  case SwFault:
    if (TEST("SwFault")) {
      constexpr auto off = FdMc3pPhaseState_Float;
      constexpr FdMc3pPhaseState states[] = {off, off, off};
      EXPECTED("mode", int32_t(FdMc3pMode_None));
      EXPECTED("sector", int32_t(FdMc3pSector_Float));
      EXPECTED("outputs", int32_t(1));
      EEND();
      Fd::Dut::WritePhaseState(FdMc3pPhaseState_HPwm, FdMc3pPhaseState_HPwm, FdMc3pPhaseState_HPwm);
      Fd::Dut::WritePhaseDuty(8192, 16384, 24576);
      Fd::Dut::SwFault();
      Fd::Dut::WriteSvm(8192, 8192);
      Fd::Dut::WritePhaseDuty(24576, 24576, 24576);
      REPORT(1, int32_t(handle.mode));
      REPORT(2, int32_t(handle.sectorLast));
      ReportOutputs(3, states, 0, 0, 0);
      REND();
    }
    break;
  case Reconfigure:
    if (TEST("Reconfigure")) {
      Fd::Dut::WriteFloat();
      EXPECTED("minDuty", int32_t(0));
      EXPECTED("maxDuty", int32_t(32767));
      EXPECTED("dtc", int32_t(655));
      EEND();
      handle.config.minDuty   = 0;
      handle.config.maxDuty   = 1;
      handle.config.pwm_hz    = 20000;
      handle.config.dtcActive = true;
      Fd::Dut::ReconfigurePwm();
      REPORT(1, int32_t(handle.minDuty));
      REPORT(2, int32_t(handle.maxDuty));
      REPORT(3, int32_t(handle.dtcComp_Q15));
      REND();
    }
    break;
  case ReconfiguredPwm:
    if (TEST("ReconfiguredPwm")) CheckPwm(idx);
    break;
  case Compensation:
    if (TEST("Compensation")) {
      Fd::Dut::WriteFloat();
      EXPECTED("positive", int32_t(12655));
      EXPECTED("negative", int32_t(11345));
      EEND();
      Fd::Dut::WriteTrap(FdMc3pSector_Trap1, 12000);
      positiveScan = true;
      StartScan(Compensation);
    }
    break;
  case Background:
    if (TEST("Background")) {
      EXPECTED("background", int32_t(1));
      EXPECTED("temp", int32_t(1000));
      EXPECTED("pot", int32_t(3000));
      EEND();
      FdAtomicU32_Store(&bgScans, 0);
      StartScan(Background);
      Fd::Dut::BgStartConv();
    }
    break;
  case Calibration:
    if (TEST("Calibration")) {
      EXPECTED("offsetU", int32_t(2304));
      EXPECTED("offsetW", int32_t(1920));
      EXPECTED("mode", int32_t(FdMc3pMode_None));
      EEND();
      Fd::Dut::WriteFloat();
      handle.config.offsetCalib = true;
      Fd::Dut::Init();
      REPORT(1, int32_t(handle.syncScale[FdMc3pSync_CsU][1]));
      REPORT(2, int32_t(handle.syncScale[FdMc3pSync_CsW][1]));
      REPORT(3, int32_t(handle.mode));
      REND();
    }
    break;
  case Terminal: return END();
  }
  if (pending) FinishScan();
}

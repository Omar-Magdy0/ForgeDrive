#include "Dvp.h"
#include "Mc3p.h"
// Scaling uses the driver's coefficient storage without starting PWM or ADC.
static FdAtomicBool unexpectedScan = {false};
void FdMc3pInst_Event(Dut, OnSyncScan)() { FdAtomicBool_Store(&unexpectedScan, true); }
void FdMc3pInst_Event(Dut, OnBgScan)() { FdAtomicBool_Store(&unexpectedScan, true); }
void PcdInit() { FdAtomicBool_Store(&unexpectedScan, false); }
void PcdCommand(uint32_t) { ERR("Unknown command"); }
void PcdDeinit() { FdAtomicBool_Store(&unexpectedScan, false); }
static void CheckScale(FdMc3pSync channel) {
  constexpr float gain   = 1.0f;
  constexpr float offset = 0.5f;
  const auto gainIdx     = EXPECTED("gain", gain, 0.0003f);
  const auto offsetIdx   = EXPECTED("offset", offset, 0.0005f);
  int16_t scale[2];
  Fd::Dut::ScaleCompute(channel, gain, offset, scale);
  Fd::Dut::ScaleSet(channel, scale);
  float actualGain, actualOffset;
  Fd::Dut::ScaleGet(channel, &actualGain, &actualOffset);
  REPORT(gainIdx, actualGain);
  REPORT(offsetIdx, actualOffset);
  if (FdAtomicBool_Load(&unexpectedScan)) ERR("Unexpected scan");
  else OK();
}
void PcdLoop(uint32_t idx) {
  switch (idx) {
  case 1:
    if (TEST("VoltageScale")) CheckScale(FdMc3pSync_VsBus);
    break;
  case 2:
    if (TEST("CurrentScale")) CheckScale(FdMc3pSync_CsBus);
    break;
  default: END(); break;
  }
}

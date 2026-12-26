#include "Dvp.h"
#include "Mc3p.h"
#include <cmath>
// Scaling uses the driver's coefficient storage without starting PWM or ADC.
static FdAtomicBool unexpectedScan = {false};
void FdMc3pInst_Event(Dut, OnSyncScan)() { FdAtomicBool_Store(&unexpectedScan, true); }
void FdMc3pInst_Event(Dut, OnBgScan)() { FdAtomicBool_Store(&unexpectedScan, true); }
void PcdInit() { FdAtomicBool_Store(&unexpectedScan, false); }
void PcdCommand(uint32_t) { ERR("Unknown command"); }
void PcdLoop(uint32_t idx) {
  if (!idx || idx == testIdxLast) return;
  if (idx > 2) return END();
  const auto channel = idx == 1 ? FdMc3pSync_VsBus : FdMc3pSync_CsBus;
  TEST(idx == 1 ? "VoltageScale" : "CurrentScale");
  constexpr float gain   = 1.0f;
  constexpr float offset = 0.5f;
  EXPECTED("gain", gain);
  EXPECTED("offset", offset);
  int16_t scale[2];
  Fd::Dut::ScaleCompute(channel, gain, offset, scale);
  Fd::Dut::ScaleSet(channel, scale);
  float actualGain, actualOffset;
  Fd::Dut::ScaleGet(channel, &actualGain, &actualOffset);
  // Allow rounding to the nearest gain coefficient and ADC count.
  if (FdAtomicBool_Load(&unexpectedScan)) ERR("Unexpected scan");
  else if (std::fabs(actualGain - gain) <= 0.0003f && std::fabs(actualOffset - offset) <= 0.0005f) OK();
  else ERR("Scale round trip");
}

#include "Dvp.h"
#include "Mc3p.h"
void FdMc3p_Bridge_OnSyncScan() {}
void FdMc3p_Bridge_OnBgScan() {}
namespace {
Dvp::Result Check(const char* step, FdMc3pSync channel, float gain, const char* expected) {
  using namespace Dvp;
  int16_t pair[2]{};
  Fd::Bridge::ScaleCompute(channel, gain, 1.65F, pair);
  Fd::Bridge::ScaleSet(channel, pair);
  float actual = 0, offset = 0;
  Fd::Bridge::ScaleGet(channel, &actual, &offset);
  if (!Send(step) || !Sample(expected, pair[0]) || !Sample("RANGE Offset 2047 2048 counts", pair[1]) ||
      !Sample("RANGE GainError 0 1 milli", static_cast<uint32_t>(fabsf(actual - gain) * 1000 + 0.5F)) ||
      !Sample("RANGE OffsetError 0 1 mV", static_cast<uint32_t>(fabsf(offset - 1.65F) * 1000 + 0.5F)))
    return Result::Error;
  return WaitNext();
}
} // namespace
Dvp::Result Dvp::Run() {
  // Scaling requires DRV, but no bridge initialization, DMA or PWM.
  Result result = Check("CASE Bus voltage", FdMc3pSync_VsBus, 10, "RANGE Multiplier 18027 18027 counts");
  if (result != Result::Next) return result;
  return Check("CASE Phase current", FdMc3pSync_CsU, 5, "RANGE Multiplier 10816 10816 counts");
}

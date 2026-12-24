#include "Timer.h"
#include "Atomic.h"
#include "Dvp.h"
namespace {
Fd::Atomic<uint32_t> periods{0};
Dvp::Result          Measure(const char* step, const char* range) {
  FdDrv_Delay(5); // Let a pending period finish before sampling.
  const uint32_t start = periods.load();
  FdDrv_Delay(100);
  const uint32_t count = periods.load() - start;
  if (!Dvp::Send(step) || !Dvp::Sample(range, count)) return Dvp::Result::Error;
  return Dvp::WaitNext();
}
} // namespace
void        FdTimer_Pulse_OnPeriod() { periods.fetch_add(1); }
void        FdTimer_Pulse_OnChannel(unsigned int) {}
Dvp::Result Dvp::Run() {
  using Timer   = Fd::Pulse;
  Result result = Timer::Init(2000) ? Result::Error : Measure("CASE Initialized", "RANGE Periods 0 0 count");
  if (result == Result::Next) result = Timer::Enable(true) ? Result::Error : Measure("CASE 2000 Hz", "RANGE Periods 195 205 count");
  if (result == Result::Next) result = Timer::Frequency(4000) ? Result::Error : Measure("CASE 4000 Hz", "RANGE Periods 390 410 count");
  if (Timer::Enable(false)) return Result::Error;
  if (result == Result::Next) result = Measure("CASE Stopped", "RANGE Periods 0 0 count");
  return result;
}

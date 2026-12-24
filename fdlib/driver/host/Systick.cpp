#include "Drv.h"
#include "Atomic.h"
#include "SilTick.h"
namespace {
uint32_t periodMs;
uint64_t generation;
void     Schedule(uint64_t session) {
  SilTick::Instance().RegisterEvent(periodMs * 1'000'000ULL, [session] {
    Fd::AtomicGuard guard;
    // A queued event can survive deinitialization and a subsequent restart.
    if (session != generation) return;
    FdDrv_OnSysTick(periodMs);
    if (session == generation) Schedule(session);
  });
}
} // namespace
bool FdDrv_SysTickInit(uint32_t period_ms) {
  Fd::AtomicGuard guard;
  if (!period_ms || periodMs) return false;
  periodMs = period_ms;
  Schedule(generation);
  return true;
}
void FdDrv_SysTickDeinit() {
  Fd::AtomicGuard guard;
  ++generation;
  periodMs = 0;
}

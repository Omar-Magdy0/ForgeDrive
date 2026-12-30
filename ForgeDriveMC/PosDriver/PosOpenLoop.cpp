#include "PosOpenLoop.h"
#include "Atomic.h"

bool PosOpenLoop::Seed() {
  remainder = 0;
  feedback.measured = false;
  feedback.aligned = true;
  feedback.speedReady = true;
  feedback.omega_Q15 = command_Q15;
  return true;
}

void PosOpenLoop::SetVelocity(int32_t turnsPerSecond_Q15) {
  Fd::AtomicGuard guard;
  command_Q15 = turnsPerSecond_Q15;
  if (feedback.valid) feedback.omega_Q15 = command_Q15;
}

void PosOpenLoop::PwmTick(uint32_t period_ns) {
  Fd::AtomicGuard guard;
  if (!feedback.valid) return;
  if (!period_ns) return Invalidate();
  // Reduce 65536 / 1e9 to 128 / 1953125 before scaling the signed product.
  constexpr int64_t divisor = NsPerSecond / 512;
  const int64_t product = int64_t(command_Q15) * period_ns;
  const int64_t fraction = (product % divisor) * 128 + remainder;
  const int64_t delta = (product / divisor) * 128 + fraction / divisor;
  remainder = fraction % divisor;
  int64_t next;
  if (__builtin_add_overflow(raw_Q31, delta, &next)) return Invalidate();
  Publish(next);
}

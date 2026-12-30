#include "PosEncoder.h"
#include "Atomic.h"

bool PosEncoder::Supports(uint32_t pairs) const {
  return config.countsPerTurn >= 6U * pairs && config.countsPerTurn <= 1000000;
}

bool PosEncoder::Acquire() {
  if (!FdEncoder_Handle(config.encoder) || (config.direction != 1 && config.direction != -1) ||
      !config.velocityWindowTicks || config.velocityWindowTicks > 256 ||
      !config.maxSpeed_rps || config.maxSpeed_rps > 65535) return false;
  FdEncoder_Init(config.encoder);
  if (config.indexReference && !FdEncoder_IndexEvent(config.encoder, true)) {
    FdEncoder_Deinit(config.encoder);
    return false;
  }
  now_ns = 0;
  return true;
}

void PosEncoder::Release() { FdEncoder_Deinit(config.encoder); }

bool PosEncoder::Seed() {
  steps = lastSteps = 0;
  window_ns = 0;
  windowTicks = 0;
  counter = FdEncoder_Read(config.encoder);
  return true;
}

bool PosEncoder::SetCommDelay(uint32_t delay_us) {
  Fd::AtomicGuard guard;
  config.delay_us = delay_us;
  pending = false;
  return true;
}

void PosEncoder::SampleEncoder(uint16_t count) {
  const uint16_t difference = count - counter;
  if (!difference) return;
  if (difference == 32768) {
    Invalidate();
    return;
  }
  counter = count;
  const int32_t delta = config.direction * (difference < 32768 ? int32_t(difference) : int32_t(difference) - 65536);
  steps += delta;
  const int64_t turns = steps / config.countsPerTurn;
  const int64_t remainder = steps % config.countsPerTurn;
  if (turns > INT32_MAX || turns < INT32_MIN) {
    Invalidate();
    return;
  }
  const int64_t old = raw_Q31;
  // Floor the signed fraction so the same count phase has the same rounding on either side of zero.
  const int64_t fraction = remainder * Turn;
  const int64_t rounded = fraction / config.countsPerTurn - (fraction % config.countsPerTurn < 0);
  int64_t position;
  if (__builtin_add_overflow(turns * Turn, rounded, &position)) {
    Invalidate();
    return;
  }
  if (!Publish(position)) return;
  if (callback && feedback.aligned) {
    const uint32_t phase = Phase(old);
    const int64_t travel = (raw_Q31 - old) * polePairs;
    const uint32_t next = Phase(raw_Q31);
    if (travel >= Turn || travel <= -Turn || SectorOf(phase) != SectorOf(next)) {
      Schedule(SectorOf(next), delta > 0 ? 1 : -1);
      if (!config.delay_us) Deliver();
    }
  }
}

void PosEncoder::Index(uint16_t count) {
  Fd::AtomicGuard guard;
  if (!feedback.valid || feedback.referenced || !config.indexReference) return;
  SampleEncoder(count);
  if (feedback.valid) Reference(0);
}

void PosEncoder::PwmTick(uint32_t period_ns) {
  Fd::AtomicGuard guard;
  if (!feedback.valid) return;
  if (!period_ns) {
    Invalidate();
    return;
  }
  now_ns += period_ns;
  // Compare against the last safe integer product without rounding the limit down.
  if (uint64_t(period_ns) * config.maxSpeed_rps > (32768ULL * NsPerSecond - 1) / config.countsPerTurn) Invalidate();
  else SampleEncoder(FdEncoder_Read(config.encoder));
  if (pending && now_ns - event.reference_ns >= uint64_t(config.delay_us) * 1000) Deliver();
}

void PosEncoder::XTick(uint32_t period_ns) {
  Fd::AtomicGuard guard;
  if (!feedback.valid) return;
  if (!period_ns) {
    Invalidate();
    return;
  }
  window_ns += period_ns;
  if (++windowTicks < config.velocityWindowTicks) return;
  const int64_t delta = steps - lastSteps;
  lastSteps = steps;
  const int64_t elapsed = window_ns;
  window_ns = 0;
  windowTicks = 0;
  // Divide by CPR first, retaining its remainder until after scaling to seconds.
  // This keeps high-count windows in range without losing fractional counts.
  int64_t scaled;
  if (__builtin_mul_overflow(delta, 32768LL, &scaled)) return Invalidate();
  const int64_t whole = scaled / config.countsPerTurn;
  const int64_t fraction = (scaled % config.countsPerTurn) * NsPerSecond / config.countsPerTurn;
  int64_t numerator;
  if (__builtin_mul_overflow(whole, NsPerSecond, &numerator) ||
      __builtin_add_overflow(numerator, fraction, &numerator)) return Invalidate();
  const int64_t speed = numerator / elapsed;
  if (speed > INT32_MAX || speed < INT32_MIN) return Invalidate();
  feedback.omega_Q15 = speed;
  feedback.speedReady = true;
}

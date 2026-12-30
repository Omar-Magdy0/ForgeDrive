#include "PosHall.h"
#include "Atomic.h"

int PosHall::Sector(uint8_t state) const {
  for (int i = 0; i < 6; ++i)
    if (config.hallOrder[i] == state) return config.direction > 0 ? i : 5 - i;
  return -1;
}

bool PosHall::Acquire() {
  if (!FdHall_Handle(config.hall) || !config.timeout_us || config.timeout_us > 1000000 ||
      config.delay_us > FdHall_MaxDelayUs || (config.direction != 1 && config.direction != -1)) return false;
  unsigned seen = 0;
  for (auto state : config.hallOrder) {
    if (!state || state >= 7 || (seen & (1U << state))) return false;
    seen |= 1U << state;
  }
  FdHall_Init(config.hall);
  FdHall_SetDelay(config.hall, config.delay_us);
  now_ns = 0;
  return true;
}

void PosHall::Release() { FdHall_Deinit(config.hall); }

bool PosHall::Seed() {
  steps = direction = 0;
  interval_ns = 0;
  interpolating = false;
  edge_ns = now_ns;
  hallState = FdHall_Read(config.hall);
  const int initial = Sector(hallState);
  if (initial < 0) return false;
  sector = initial;
  electricalZero = (2 * initial + 1) * Turn / 12;
  feedback.aligned = true;
  return true;
}

bool PosHall::SetCommDelay(uint32_t delay_us) {
  Fd::AtomicGuard guard;
  if (delay_us > FdHall_MaxDelayUs || !FdHall_Handle(config.hall)) return false;
  config.delay_us = delay_us;
  return !feedback.valid || FdHall_SetDelay(config.hall, delay_us);
}

void PosHall::Commutate() {
  Fd::AtomicGuard guard;
  if (pending) Deliver();
}

void PosHall::PwmTick(uint32_t period_ns) {
  Fd::AtomicGuard guard;
  if (!feedback.valid) return;
  if (!period_ns) return Invalidate();
  now_ns += period_ns;
  Interpolate();
}

void PosHall::HallChange(uint8_t previous, uint8_t current, uint32_t elapsedUs) {
  Fd::AtomicGuard guard;
  if (!feedback.valid || current == hallState) return;
  const int next = Sector(current);
  const int distance = (next + 6 - sector) % 6;
  if (previous != hallState || next < 0 || (distance != 1 && distance != 5)) {
    Invalidate();
    return;
  }
  const int8_t sign = distance == 1 ? 1 : -1;
  interval_ns = direction == sign && elapsedUs != FdHall_UnknownInterval && elapsedUs <= config.timeout_us
                    ? uint64_t(elapsedUs) * 1000 : 0;
  edge_ns = now_ns;
  direction = sign;
  sector = next;
  hallState = current;
  steps += sign;
  feedback.speedReady = feedback.speedReady || interval_ns != 0;
  feedback.omega_Q15 = interval_ns ? sign * (32768LL * NsPerSecond / (6 * polePairs * int64_t(interval_ns))) : 0;
  interpolating = true;
  Interpolate();
  if (callback && feedback.valid) {
    // Classify the centre of the entered sector, away from the quantized edge.
    const uint32_t centre = Phase(raw_Q31) + sign * (Turn / 12);
    Schedule(SectorOf(centre), sign);
    if (!config.delay_us) Deliver();
  }
}

void PosHall::Interpolate() {
  const uint64_t age = now_ns - edge_ns;
  if (age >= uint64_t(config.timeout_us) * 1000) {
    feedback.omega_Q15 = 0;
    feedback.speedReady = true;
    interval_ns = 0;
    direction = 0;
    interpolating = false;
    return;
  }
  if (!interpolating) return;
  interpolating = interval_ns && age < interval_ns;
  int64_t fraction = 0;
  if (interval_ns) fraction = age >= interval_ns ? Turn : int64_t(age) * Turn / int64_t(interval_ns);
  // The startup sector midpoint is zero mechanical displacement.
  const int64_t divisor = 6 * polePairs;
  const int64_t turns = steps / divisor;
  if (turns > INT32_MAX || turns < INT32_MIN) {
    Invalidate();
    return;
  }
  const int64_t part = ((steps % divisor) * Turn + direction * (fraction - Turn / 2)) / divisor;
  int64_t position;
  if (__builtin_add_overflow(turns * Turn, part, &position)) Invalidate();
  else Publish(position);
}


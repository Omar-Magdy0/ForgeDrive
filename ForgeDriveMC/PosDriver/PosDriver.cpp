#include "PosDriver.h"
#include "Atomic.h"

namespace {
constexpr uint32_t Mask = 0x7fffffff;
constexpr int64_t NsPerSecond = 1000000000;

uint8_t SectorOf(uint32_t phase) {
  return (uint64_t(phase & Mask) * 6) >> 31;
}
}

int PosDriver::Sector(uint8_t state) const {
  for (int i = 0; i < 6; ++i)
    if (config.hallOrder[i] == state) return config.direction > 0 ? i : 5 - i;
  return -1;
}

bool PosDriver::Init() {
  Fd::AtomicGuard guard;
  Deinit();
  if (config.source != Source::Hall && config.source != Source::Encoder) return false;
  if (!config.polePairs || (config.direction != 1 && config.direction != -1) || !config.maxSpeed_rps || config.maxSpeed_rps > 65535) return false;
  if (config.source == Source::Hall) {
    if (!FdHall_Handle(config.hall) || !config.timeout_us || config.timeout_us > 1000000) return false;
    unsigned seen = 0;
    for (auto state : config.hallOrder) {
      if (!state || state >= 7 || (seen & (1U << state))) return false;
      seen |= 1U << state;
    }
    FdHall_Init(config.hall);
  } else {
    if (!FdEncoder_Handle(config.encoder) || config.countsPerTurn < 6U * config.polePairs || config.countsPerTurn > 1000000) return false;
    FdEncoder_Init(config.encoder);
    if (config.indexReference && !FdEncoder_IndexEvent(config.encoder, true)) {
      FdEncoder_Deinit(config.encoder);
      return false;
    }
  }
  active = true;
  now_ns = 0;
  return Start();
}

void PosDriver::Deinit() {
  Fd::AtomicGuard guard;
  if (active) {
    if (config.source == Source::Hall) FdHall_Deinit(config.hall);
    else FdEncoder_Deinit(config.encoder);
  }
  active = false;
  Invalidate();
}

bool PosDriver::Reset() {
  Fd::AtomicGuard guard;
  return active && Start();
}

bool PosDriver::SetPolePairs(uint32_t polePairs) {
  Fd::AtomicGuard guard;
  if (!polePairs || polePairs > 255 || (config.source == Source::Encoder && config.countsPerTurn < 6 * polePairs)) return false;
  if (config.polePairs != polePairs) {
    config.polePairs = polePairs;
    if (active) Start();
  }
  return true;
}

bool PosDriver::Start() {
  feedback = {};
  pending = false;
  direction = 0;
  interval_ns = 0;
  interpolating = false;
  edge_ns = now_ns;
  steps = lastSteps = 0;
  raw_Q31 = origin_Q31 = 0;
  reference_Q31 = config.mechanicalOffset_Q31;
  electricalZero = 0;
  if (config.source == Source::Hall) {
    hallState = FdHall_Read(config.hall);
    const int initial = Sector(hallState);
    if (initial < 0) return false;
    sector = initial;
    electricalZero = (2 * initial + 1) * Turn / 12;
    feedback.aligned = true;
  } else {
    counter = FdEncoder_Read(config.encoder);
  }
  feedback.valid = true;
  return Publish(0);
}

void PosDriver::Invalidate() {
  feedback.valid = feedback.aligned = feedback.referenced = feedback.speedReady = false;
  feedback.omega_Q15 = 0;
  pending = false;
}

bool PosDriver::Publish(int64_t position_Q31) {
  int64_t delta;
  int64_t theta;
  if (__builtin_sub_overflow(position_Q31, origin_Q31, &delta) || __builtin_add_overflow(reference_Q31, delta, &theta)) {
    Invalidate();
    return false;
  }
  raw_Q31 = position_Q31;
  feedback.theta_Q31 = theta;
  const uint32_t phase = uint32_t(raw_Q31) * config.polePairs + electricalZero + (uint32_t(config.electricalOffset_Q15) << 16);
  feedback.eTheta_Q15 = (phase & Mask) >> 16;
  return true;
}

bool PosDriver::Reference(int64_t position_Q31) {
  Fd::AtomicGuard guard;
  if (!feedback.valid) return false;
  origin_Q31 = raw_Q31;
  reference_Q31 = feedback.theta_Q31 = position_Q31;
  feedback.referenced = true;
  pending = false;
  return true;
}

bool PosDriver::Align(int16_t angle_Q15) {
  Fd::AtomicGuard guard;
  if (!feedback.valid) return false;
  electricalZero = (uint32_t(angle_Q15) << 16) - uint32_t(raw_Q31) * config.polePairs;
  feedback.aligned = true;
  pending = false;
  return Publish(raw_Q31);
}

void PosDriver::SetElectricalOffset(int16_t offset_Q15) {
  Fd::AtomicGuard guard;
  config.electricalOffset_Q15 = offset_Q15;
  pending = false;
  if (feedback.valid) Publish(raw_Q31);
}

void PosDriver::SetCommDelay(uint32_t delay_us) {
  Fd::AtomicGuard guard;
  config.delay_us = delay_us;
  pending = false;
}

void PosDriver::SetCommutation(Callback notify, void* user) {
  Fd::AtomicGuard guard;
  callback = notify;
  context = user;
  pending = false;
}

void PosDriver::Schedule(uint8_t next, int8_t sign) {
  if (!callback || !feedback.Ready()) return;
  event = {next, sign, now_ns, now_ns};
  pending = true;
  if (!config.delay_us) Deliver();
}

void PosDriver::Deliver() {
  pending = false;
  event.delivery_ns = now_ns;
  callback(context, event);
}

void PosDriver::HallChange(uint8_t previous, uint8_t current) {
  Fd::AtomicGuard guard;
  if (!feedback.valid || config.source != Source::Hall || current == hallState) return;
  const int next = Sector(current);
  const int distance = (next + 6 - sector) % 6;
  if (previous != hallState || next < 0 || (distance != 1 && distance != 5)) {
    Invalidate();
    return;
  }
  const int8_t sign = distance == 1 ? 1 : -1;
  const uint64_t elapsed = now_ns - edge_ns;
  interval_ns = direction == sign && elapsed && elapsed <= uint64_t(config.timeout_us) * 1000 ? elapsed : 0;
  edge_ns = now_ns;
  direction = sign;
  sector = next;
  hallState = current;
  steps += sign;
  feedback.speedReady = feedback.speedReady || interval_ns != 0;
  feedback.omega_Q15 = interval_ns ? sign * (32768LL * NsPerSecond / (6 * config.polePairs * int64_t(interval_ns))) : 0;
  interpolating = true;
  Interpolate();
  if (callback && feedback.valid) {
    // Classify the centre of the entered sector, away from the quantized edge.
    const uint32_t centre = (uint32_t(raw_Q31) * config.polePairs + electricalZero +
                             (uint32_t(config.electricalOffset_Q15) << 16)) + sign * (Turn / 12);
    Schedule(SectorOf(centre), sign);
  }
}

void PosDriver::Interpolate() {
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
  const int64_t divisor = 6 * config.polePairs;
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

void PosDriver::SampleEncoder(uint16_t count) {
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
    const uint32_t phase = (uint32_t(old) * config.polePairs + electricalZero + (uint32_t(config.electricalOffset_Q15) << 16)) & Mask;
    const int64_t travel = (raw_Q31 - old) * config.polePairs;
    const uint32_t next = (phase + uint32_t(travel)) & Mask;
    if (travel >= Turn || travel <= -Turn || SectorOf(phase) != SectorOf(next)) Schedule(SectorOf(next), delta > 0 ? 1 : -1);
  }
}

void PosDriver::Index(uint16_t count) {
  Fd::AtomicGuard guard;
  if (!feedback.valid || feedback.referenced || config.source != Source::Encoder || !config.indexReference) return;
  SampleEncoder(count);
  if (feedback.valid) Reference(0);
}

void PosDriver::PwmTick(uint32_t period_ns) {
  Fd::AtomicGuard guard;
  if (!feedback.valid) return;
  if (!period_ns) {
    Invalidate();
    return;
  }
  now_ns += period_ns;
  if (config.source == Source::Hall) Interpolate();
  else if (uint64_t(period_ns) * config.maxSpeed_rps >= 32768ULL * NsPerSecond / config.countsPerTurn) Invalidate();
  else SampleEncoder(FdEncoder_Read(config.encoder));
  if (pending && now_ns - event.reference_ns >= uint64_t(config.delay_us) * 1000) Deliver();
}

void PosDriver::XTick(uint32_t period_ns) {
  Fd::AtomicGuard guard;
  if (!feedback.valid || config.source != Source::Encoder) return;
  if (!period_ns) {
    Invalidate();
    return;
  }
  const int64_t delta = steps - lastSteps;
  lastSteps = steps;
  if (delta > INT64_MAX / (32768LL * NsPerSecond) || delta < -INT64_MAX / (32768LL * NsPerSecond)) {
    Invalidate();
    return;
  }
  const int64_t speed = delta * (32768LL * NsPerSecond) / (int64_t(config.countsPerTurn) * period_ns);
  if (speed > INT32_MAX || speed < INT32_MIN) {
    Invalidate();
    return;
  }
  feedback.omega_Q15 = speed;
  feedback.speedReady = true;
}

PosDriver::Config PosDriver::Settings() const {
  Fd::AtomicGuard guard;
  return config;
}

PosDriver::Feedback PosDriver::Read() const {
  Fd::AtomicGuard guard;
  return feedback;
}

bool PosDriver::ElectricalAngle(int16_t& angle_Q15) const {
  Fd::AtomicGuard guard;
  if (!feedback.Ready()) return false;
  angle_Q15 = feedback.eTheta_Q15;
  return true;
}

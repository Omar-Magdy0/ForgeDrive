#include "PosDriver.h"
#include "Atomic.h"

bool PosDriver::Init() {
  Fd::AtomicGuard guard;
  Deinit();
  if (!polePairs || !Supports(polePairs) || !Acquire()) return false;
  active = true;
  return Start();
}

void PosDriver::Deinit() {
  Fd::AtomicGuard guard;
  if (active) Release();
  active = false;
  Invalidate();
}

bool PosDriver::Reset() {
  Fd::AtomicGuard guard;
  return active && Start();
}

bool PosDriver::SetPolePairs(uint32_t pairs) {
  Fd::AtomicGuard guard;
  if (!pairs || pairs > 255 || !Supports(pairs)) return false;
  if (polePairs != pairs) {
    polePairs = pairs;
    if (active) Start();
  }
  return true;
}

uint8_t PosDriver::PolePairs() const {
  Fd::AtomicGuard guard;
  return polePairs;
}

int16_t PosDriver::ElectricalOffset_Q15() const {
  Fd::AtomicGuard guard;
  return electricalOffset_Q15;
}

bool PosDriver::Start() {
  feedback = {};
  Cancel();
  raw_Q31 = origin_Q31 = 0;
  reference_Q31 = mechanicalOffset_Q31;
  electricalZero = 0;
  if (!Seed()) return false;
  feedback.valid = true;
  return Publish(0);
}

uint32_t PosDriver::Phase(int64_t position_Q31) const {
  return (uint32_t(position_Q31) * polePairs + electricalZero + (uint32_t(electricalOffset_Q15) << 16)) & 0x7fffffff;
}

void PosDriver::Invalidate() {
  feedback.valid = feedback.aligned = feedback.referenced = feedback.speedReady = false;
  feedback.omega_Q15 = 0;
  Cancel();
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
  feedback.eTheta_Q15 = Phase(raw_Q31) >> 16;
  return true;
}

bool PosDriver::Reference(int64_t position_Q31) {
  Fd::AtomicGuard guard;
  if (!feedback.valid) return false;
  origin_Q31 = raw_Q31;
  reference_Q31 = feedback.theta_Q31 = position_Q31;
  feedback.referenced = true;
  Cancel();
  return true;
}

bool PosDriver::Align(int16_t angle_Q15) {
  Fd::AtomicGuard guard;
  if (!feedback.valid) return false;
  electricalZero = (uint32_t(angle_Q15) << 16) - uint32_t(raw_Q31) * polePairs;
  feedback.aligned = true;
  Cancel();
  return Publish(raw_Q31);
}

void PosDriver::SetElectricalOffset(int16_t offset_Q15) {
  Fd::AtomicGuard guard;
  electricalOffset_Q15 = offset_Q15;
  Cancel();
  if (feedback.valid) Publish(raw_Q31);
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

uint8_t PosSensor::SectorOf(uint32_t phase) {
  return (uint64_t(phase & 0x7fffffff) * 6) >> 31;
}

void PosSensor::SetCommutation(Callback notify, void* user) {
  Fd::AtomicGuard guard;
  callback = notify;
  context = user;
  pending = false;
}

void PosSensor::Schedule(uint8_t next, int8_t sign) {
  if (!callback || !feedback.Ready()) return;
  event = {next, sign, now_ns, now_ns};
  pending = true;
}

void PosSensor::Deliver() {
  pending = false;
  event.delivery_ns = now_ns;
  callback(context, event);
}

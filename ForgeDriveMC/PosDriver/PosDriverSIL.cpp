#include "PosDriverSIL.h"
#include <cmath>

namespace {
constexpr double RadiansPerTurn = 2 * M_PI;
}
#if defined(FDMC_POSITION_Model)
#include "Atomic.h"

bool PosModel::Seed() {
  feedback.aligned = true;
  feedback.referenced = true;
  feedback.speedReady = true;
  return true;
}

void PosModel::Update(const Sil& motor) {
  Fd::AtomicGuard guard;
  if (!feedback.valid) return;
  const double position = motor.state.theta * double(Turn) / RadiansPerTurn;
  const double velocity = motor.state.omega * 32768 / RadiansPerTurn;
  const double phase = motor.state.theta * motor.param.motor_pp + motor.param.motor_rotorOffset;
  if (!(position >= -0x1p63 && position < 0x1p63 && velocity >= INT32_MIN && velocity <= INT32_MAX &&
        std::isfinite(phase))) return Invalidate();
  const int64_t raw = std::llround(position);
  const uint32_t electrical = std::llround(std::fmod(phase, RadiansPerTurn) * double(Turn) / RadiansPerTurn);
  electricalZero = electrical - uint32_t(raw) * polePairs;
  if (Publish(raw)) feedback.omega_Q15 = std::llround(velocity);
}

#elif defined(FDMC_POSITION_Hall)
void SilPosition::Seed(PosHall& position, const Sil& motor) {
  Update(position, motor);
  position.Reset();
}

void SilPosition::Update(const PosHall& position, const Sil& motor) {
  const auto& cfg = position.Settings();
  const double angle = motor.state.theta * motor.param.motor_pp + motor.param.motor_rotorOffset;
  int sector = int(std::floor(std::fmod(angle, RadiansPerTurn) * 6 / RadiansPerTurn));
  if (sector < 0) sector += 6;
  FdHall_Input(cfg.hall, cfg.hallOrder[cfg.direction > 0 ? sector : 5 - sector]);
}
#elif defined(FDMC_POSITION_Encoder)
namespace {
int64_t Count(const PosEncoder::Config& cfg, const Sil& motor) {
  return std::llround(motor.state.theta * cfg.countsPerTurn / RadiansPerTurn);
}
}

void SilPosition::Seed(PosEncoder& position, const Sil& motor) {
  const auto& cfg = position.Settings();
    lastCount = Count(cfg, motor);
    // The virtual rotor starts with a known electrical and mechanical reference.
    position.Align(int16_t(std::llround((motor.state.theta * motor.param.motor_pp + motor.param.motor_rotorOffset) * 32768 / RadiansPerTurn) & 0x7fff));
    position.Reference(std::llround(motor.state.theta * 2147483648.0 / RadiansPerTurn));
}

void SilPosition::Update(const PosEncoder& position, const Sil& motor) {
  const auto& cfg = position.Settings();
    const int64_t count = Count(cfg, motor);
    const int64_t delta = count - lastCount;
    if (delta) {
      FdEncoder_Move(cfg.encoder, int32_t(delta * cfg.direction));
      lastCount = count;
    }
}
#endif

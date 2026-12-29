#include "PosDriverSIL.h"
#include <cmath>

namespace {
constexpr double Turn = 2 * M_PI;
int64_t Count(const PosDriver::Config& cfg, const Sil& motor) {
  return std::llround(motor.state.theta * cfg.countsPerTurn / Turn);
}
}

void SilPosition::Seed(PosDriver& position, const Sil& motor) {
  const auto cfg = position.Settings();
  if (cfg.source == PosDriver::Source::Encoder) {
    lastCount = Count(cfg, motor);
    // The virtual rotor starts with a known electrical and mechanical reference.
    position.Align(int16_t(std::llround((motor.state.theta * motor.param.motor_pp + motor.param.motor_rotorOffset) * 32768 / Turn) & 0x7fff));
    position.Reference(std::llround(motor.state.theta * 2147483648.0 / Turn));
  } else {
    Update(position, motor);
    position.Reset();
  }
}

void SilPosition::Update(const PosDriver& position, const Sil& motor) {
  const auto cfg = position.Settings();
  if (cfg.source == PosDriver::Source::Hall) {
    const double angle = motor.state.theta * motor.param.motor_pp + motor.param.motor_rotorOffset;
    int sector = int(std::floor(std::fmod(angle, Turn) * 6 / Turn));
    if (sector < 0) sector += 6;
    FdHall_Input(cfg.hall, cfg.hallOrder[cfg.direction > 0 ? sector : 5 - sector]);
  } else {
    const int64_t count = Count(cfg, motor);
    const int64_t delta = count - lastCount;
    if (delta) {
      FdEncoder_Move(cfg.encoder, int32_t(delta * cfg.direction));
      lastCount = count;
    }
  }
}

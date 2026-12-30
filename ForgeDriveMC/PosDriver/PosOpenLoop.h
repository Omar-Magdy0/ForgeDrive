#pragma once
#include "PosDriver.h"

class PosOpenLoop final : public PosDriver {
public:
  struct Config {
    uint8_t polePairs = 6;
    int64_t mechanicalOffset_Q31 = 0;
    int16_t electricalOffset_Q15 = 0;
  };
  explicit PosOpenLoop(const Config& cfg)
      : PosDriver(cfg.polePairs, cfg.mechanicalOffset_Q31, cfg.electricalOffset_Q15) {}
  void SetVelocity(int32_t turnsPerSecond_Q15);
  Source GetSource() const override { return Source::OpenLoop; }
  void PwmTick(uint32_t period_ns) override;
  void XTick(uint32_t) override {}

private:
  bool Seed() override;
  int32_t command_Q15 = 0;
  int32_t remainder = 0;
};

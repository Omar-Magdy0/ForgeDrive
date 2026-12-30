#pragma once
#include "PosDriver.h"
#include "Encoder.h"

class PosEncoder final : public PosSensor {
public:
  struct Config {
    FdEncoderInst encoder = FdEncoderInst_Encoder1;
    uint8_t polePairs = 6;
    int8_t direction = 1;
    uint32_t countsPerTurn = 4096;
    uint32_t maxSpeed_rps = 100;
    int64_t mechanicalOffset_Q31 = 0;
    int16_t electricalOffset_Q15 = 0;
    uint32_t delay_us = 0;
    bool indexReference = false;
    uint16_t velocityWindowTicks = 1;
  };
  explicit PosEncoder(const Config& cfg)
      : PosSensor(cfg.polePairs, cfg.mechanicalOffset_Q31, cfg.electricalOffset_Q15), config(cfg) {}
  Source GetSource() const override { return Source::Encoder; }
  void PwmTick(uint32_t period_ns) override;
  void XTick(uint32_t period_ns) override;
  bool SetCommDelay(uint32_t delay_us);
  void Index(uint16_t count);
  const Config& Settings() const { return config; }

private:
  Config config;
  int64_t steps = 0;
  bool Acquire() override;
  void Release() override;
  bool Seed() override;
  int64_t lastSteps = 0;
  uint64_t window_ns = 0;
  uint16_t windowTicks = 0;
  uint16_t counter = 0;
  void SampleEncoder(uint16_t count);
  bool Supports(uint32_t pairs) const override;

};

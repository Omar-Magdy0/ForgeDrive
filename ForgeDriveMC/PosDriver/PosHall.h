#pragma once
#include "PosDriver.h"
#include "Hall.h"

class PosHall final : public PosSensor {
public:
  struct Config {
    FdHallInst hall = FdHallInst_Hall1;
    uint8_t polePairs = 6;
    int8_t direction = 1;
    uint8_t hallOrder[6] = {1, 5, 4, 6, 2, 3};
    uint32_t timeout_us = 100000;
    int64_t mechanicalOffset_Q31 = 0;
    int16_t electricalOffset_Q15 = 0;
    uint32_t delay_us = 0;
  };
  explicit PosHall(const Config& cfg)
      : PosSensor(cfg.polePairs, cfg.mechanicalOffset_Q31, cfg.electricalOffset_Q15), config(cfg) {}
  Source GetSource() const override { return Source::Hall; }
  void PwmTick(uint32_t period_ns) override;
  void XTick(uint32_t) override {}
  bool SetCommDelay(uint32_t delay_us);
  void HallChange(uint8_t previous, uint8_t current, uint32_t elapsedUs);
  void Commutate();
  const Config& Settings() const { return config; }

private:
  Config config;
  int64_t steps = 0;
  bool Acquire() override;
  void Release() override;
  bool Seed() override;
  uint8_t hallState = 0;
  uint8_t sector = 0;
  int8_t direction = 0;
  uint64_t edge_ns = 0;
  uint64_t interval_ns = 0;
  bool interpolating = false;
  int Sector(uint8_t state) const;
  void Interpolate();

};

#pragma once
#include "PosDriver.h"
#include "sil.h"

// One simulated sensor per motor. Called by the motor model's scan producer.
class SilPosition {
  int64_t lastCount = 0;
public:
  void Seed(PosDriver& position, const Sil& motor);
  void Update(const PosDriver& position, const Sil& motor);
};

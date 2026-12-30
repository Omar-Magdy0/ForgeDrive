#pragma once
#include "sil.h"

#if defined(FDMC_POSITION_Model)
#include "PosDriver.h"

class PosModel final : public PosDriver {
public:
  PosModel() : PosDriver(6, 0, 0) {}
  Source GetSource() const override { return Source::Model; }
  void PwmTick(uint32_t) override {}
  void XTick(uint32_t) override {}
  void Update(const Sil& motor);

private:
  bool Seed() override;
};

#elif defined(FDMC_POSITION_Hall)
#include "PosHall.h"
class SilPosition {
public:
  void Seed(PosHall& position, const Sil& motor);
  void Update(const PosHall& position, const Sil& motor);
};
#elif defined(FDMC_POSITION_Encoder)
#include "PosEncoder.h"
class SilPosition {
  int64_t lastCount = 0;
public:
  void Seed(PosEncoder& position, const Sil& motor);
  void Update(const PosEncoder& position, const Sil& motor);
};
#endif

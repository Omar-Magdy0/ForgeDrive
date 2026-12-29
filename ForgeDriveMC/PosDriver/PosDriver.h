#pragma once
#include "Encoder.h"
#include "Hall.h"
#include <cstdint>

class PosDriver {
public:
  enum class Source { Hall, Encoder };
  struct Config {
    Source source = Source::Hall;
    FdHallInst hall = FdHallInst_Hall1;
    FdEncoderInst encoder = FdEncoderInst_Encoder1;
    uint8_t polePairs = 6;
    int8_t direction = 1;
    uint8_t hallOrder[6] = {1, 5, 4, 6, 2, 3};
    uint32_t countsPerTurn = 4096;
    uint32_t timeout_us = 100000;
    uint32_t maxSpeed_rps = 100;
    int64_t mechanicalOffset_Q31 = 0;
    int16_t electricalOffset_Q15 = 0;
    uint32_t delay_us = 0;
    bool indexReference = false;
  };
  struct Feedback {
    int64_t theta_Q31 = 0;
    int32_t omega_Q15 = 0;
    int16_t eTheta_Q15 = 0;
    bool valid = false;
    bool referenced = false;
    bool aligned = false;
    bool speedReady = false;
    bool Ready() const { return valid && aligned; }
    int32_t MechanicalAngle() const { return theta_Q31 & 0x7fffffff; }
  };
  struct Commutation {
    uint8_t sector;
    int8_t direction;
    uint64_t reference_ns;
    uint64_t delivery_ns;
  };
  using Callback = void (*)(void*, Commutation);

  explicit PosDriver(const Config& config) : config(config) {}
  PosDriver(const PosDriver&) = delete;
  PosDriver& operator=(const PosDriver&) = delete;
  bool Init();
  void Deinit();
  bool Reset();
  bool SetPolePairs(uint32_t polePairs);
  bool Reference(int64_t position_Q31);
  bool Align(int16_t angle_Q15);
  void SetElectricalOffset(int16_t offset_Q15);
  void SetCommDelay(uint32_t delay_us);
  void SetCommutation(Callback callback, void* context = nullptr);
  void PwmTick(uint32_t period_ns);
  void XTick(uint32_t period_ns);
  Feedback Read() const;
  bool ElectricalAngle(int16_t& angle_Q15) const;

  // Application bindings for the generated sensor events.
  void HallChange(uint8_t previous, uint8_t current);
  void Index(uint16_t count);
  Config Settings() const;

private:
  static constexpr int64_t Turn = int64_t{1} << 31;
  Config config;
  Feedback feedback{};
  bool active = false;
  uint64_t now_ns = 0;
  int64_t raw_Q31 = 0;
  int64_t origin_Q31 = 0;
  int64_t reference_Q31 = 0;
  uint32_t electricalZero = 0;
  int64_t steps = 0;
  int64_t lastSteps = 0;
  uint16_t counter = 0;
  uint8_t hallState = 0;
  uint8_t sector = 0;
  int8_t direction = 0;
  uint64_t edge_ns = 0;
  uint64_t interval_ns = 0;
  Callback callback = nullptr;
  void* context = nullptr;
  bool pending = false;
  bool interpolating = false;
  Commutation event{};

  bool Start();
  void Invalidate();
  int Sector(uint8_t state) const;
  bool Publish(int64_t position_Q31);
  void SampleEncoder(uint16_t count);
  void Interpolate();
  void Schedule(uint8_t next, int8_t sign);
  void Deliver();
};

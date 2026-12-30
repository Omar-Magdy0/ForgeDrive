#pragma once
#include <cstdint>

class PosDriver {
public:
  enum class Source { Hall, Encoder, Model, OpenLoop };
  virtual Source GetSource() const = 0;
  struct Feedback {
    int64_t theta_Q31 = 0;
    int32_t omega_Q15 = 0;
    int16_t eTheta_Q15 = 0;
    bool measured = true;
    bool valid = false;
    bool referenced = false;
    bool aligned = false;
    bool speedReady = false;
    bool Ready() const { return valid && aligned; }
    int32_t MechanicalAngle() const { return theta_Q31 & 0x7fffffff; }
  };
  PosDriver(const PosDriver&) = delete;
  PosDriver& operator=(const PosDriver&) = delete;
  bool Init();
  void Deinit();
  bool Reset();
  bool SetPolePairs(uint32_t polePairs);
  uint8_t PolePairs() const;
  int64_t MechanicalOffset_Q31() const { return mechanicalOffset_Q31; }
  int16_t ElectricalOffset_Q15() const;
  bool Reference(int64_t position_Q31);
  bool Align(int16_t angle_Q15);
  void SetElectricalOffset(int16_t offset_Q15);
  virtual void PwmTick(uint32_t period_ns) = 0;
  virtual void XTick(uint32_t period_ns) = 0;
  Feedback Read() const;
  bool ElectricalAngle(int16_t& angle_Q15) const;

protected:
  ~PosDriver() = default;
  static constexpr int64_t Turn = int64_t{1} << 31;
  static constexpr int64_t NsPerSecond = 1000000000;
  PosDriver(uint8_t pairs, int64_t offset, int16_t phase)
      : polePairs(pairs), electricalOffset_Q15(phase), mechanicalOffset_Q31(offset) {}
  uint8_t polePairs;
  Feedback feedback{};
  int64_t raw_Q31 = 0;
  uint32_t electricalZero = 0;
  int16_t electricalOffset_Q15;
  bool Publish(int64_t position_Q31);
  void Invalidate();
  uint32_t Phase(int64_t position_Q31) const;

private:
  bool active = false;
  const int64_t mechanicalOffset_Q31;
  int64_t origin_Q31 = 0;
  int64_t reference_Q31 = 0;
  bool Start();
  virtual bool Supports(uint32_t) const { return true; }
  virtual bool Acquire() { return true; }
  virtual void Release() {}
  virtual bool Seed() = 0;
  virtual void Cancel() {}
};

class PosSensor : public PosDriver {
public:
  struct Commutation {
    uint8_t sector;
    int8_t direction;
    uint64_t reference_ns;
    uint64_t delivery_ns;
  };
  using Callback = void (*)(void*, Commutation);

  void SetCommutation(Callback callback, void* context = nullptr);

protected:
  using PosDriver::PosDriver;
  static uint8_t SectorOf(uint32_t phase);
  uint64_t now_ns = 0;
  Callback callback = nullptr;
  bool pending = false;
  Commutation event{};
  void Schedule(uint8_t next, int8_t sign);
  void Deliver();
  void Cancel() override { pending = false; }

private:
  void* context = nullptr;
};

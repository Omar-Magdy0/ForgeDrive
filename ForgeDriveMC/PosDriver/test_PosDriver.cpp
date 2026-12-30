#include "SilTick.h"
#include "PosDriverSIL.h"
#include "PosOpenLoop.h"
#include "PmsmControl.h"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <thread>
#include <vector>

#if defined(FDMC_POSITION_Hall)
using Sensor = PosHall;
#elif defined(FDMC_POSITION_Encoder)
using Sensor = PosEncoder;
#elif defined(FDMC_POSITION_Model)
using Sensor = PosModel;
#else
using Sensor = PosOpenLoop;
#endif
namespace {
constexpr int64_t Turn = 1LL << 31;
constexpr uint32_t Pwm_ns = 50000;
#if defined(FDMC_POSITION_Hall) || defined(FDMC_POSITION_Encoder)
Sensor* sensor;
#if defined(FDMC_POSITION_Hall)
unsigned hallEdges;
uint32_t hallElapsedUs;
#endif
std::vector<PosSensor::Commutation> events;
void Notify(void*, PosSensor::Commutation event) { events.push_back(event); }

#endif
void Tick(PosDriver& position, unsigned count) {
  for (unsigned i = 0; i < count; ++i) {
    SilTick::Instance().AdvanceExt(Pwm_ns);
    position.PwmTick(Pwm_ns);
  }
}
}

#if defined(FDMC_POSITION_Hall)
void FdHallInst_Event(Hall1, OnChange)(uint8_t previous, uint8_t current, uint32_t elapsedUs) {
  ++hallEdges;
  hallElapsedUs = elapsedUs;
  sensor->HallChange(previous, current, elapsedUs);
}
void FdHallInst_Event(Hall1, OnCommutation)() { sensor->Commutate(); }
#elif defined(FDMC_POSITION_Encoder)
void FdEncoderInst_Event(Encoder1, OnIndex)(uint16_t count) { sensor->Index(count); }

#endif
// The fixture supplies only the bridge. Position inputs use the generated Host drivers.
FdMc3pHandle MC3P1{};
void PrvMc3p_MC3P1_HwInit(FdMc3pHandle*) {}
void PrvMc3p_MC3P1_OffsetCalib(FdMc3pHandle*) {}
void PrvMc3p_MC3P1_SectorUpdate(FdMc3pHandle* h, FdMc3pSector sector) { h->sectorLast = sector; }
void FdMc3p_MC3P1_ReconfigurePwm(FdMc3pHandle*) {}
void FdMc3p_MC3P1_WritePhaseState(FdMc3pHandle*, FdMc3pPhaseState, FdMc3pPhaseState, FdMc3pPhaseState) {}
void FdMc3p_MC3P1_WritePhaseDuty(FdMc3pHandle*, int16_t, int16_t, int16_t) {}
void FdMc3p_MC3P1_ReadSync(FdMc3pHandle*, void* scan) { *static_cast<FdMc3pSvmData*>(scan) = {.vBus_Q15 = FDMC3P_F2VS(36)}; }

namespace {
#if defined(FDMC_POSITION_Hall)
void Configuration() {
  PosHall invalidMap({.hallOrder = {1, 1, 4, 6, 2, 3}});
  assert(!invalidMap.Init());
}
#elif defined(FDMC_POSITION_Encoder)
void Configuration() {
  PosEncoder invalidEncoder({.countsPerTurn = 0});
  assert(!invalidEncoder.Init());
  PosEncoder position({.direction = -1, .mechanicalOffset_Q31 = Turn});
  sensor = &position;
  assert(position.Init());
  assert(position.Read().theta_Q31 == Turn && !position.Read().referenced);
  assert(!position.SetPolePairs(0) && !position.SetPolePairs(256));
  assert(position.Align(0));
  Fd::Encoder1::Move(1024);
  Tick(position, 1);
  assert(position.Read().theta_Q31 == Turn * 3 / 4);
  assert(position.Read().eTheta_Q15 == 16384);
  assert(position.SetPolePairs(4));
  assert(!position.Read().aligned && position.Read().theta_Q31 == Turn);
  position.Deinit();
}

#endif
#if defined(FDMC_POSITION_Hall)
void Hall() {
  PosHall position({.polePairs = 2, .timeout_us = 10000});
  sensor = &position;
  Fd::Hall1::Input(0);
  assert(!position.Init());
  Fd::Hall1::Input(1);
  assert(position.Reset());
  auto start = position.Read();
  assert(start.Ready() && !start.referenced && !start.speedReady && start.eTheta_Q15 == 32768 / 12);
  events.clear();
  position.SetCommutation(Notify);
  Fd::Hall1::Input(1);
  assert(events.empty());
  Tick(position, 20);
  Fd::Hall1::Input(5);
  assert(events.size() == 1 && events.back().sector == 1 && events.back().direction == 1);
  Tick(position, 20);
  Fd::Hall1::Input(4);
  assert(position.Read().omega_Q15 == 32768 * 1000 / 12);
  auto edge = position.Read();
  Tick(position, 10);
  assert(std::abs(position.Read().theta_Q31 - edge.theta_Q31 - Turn / 24) <= 1);
  Tick(position, 10);
  auto end = position.Read();
  Tick(position, 200);
  assert(position.Read().theta_Q31 == end.theta_Q31 && position.Read().omega_Q15 == 0);
  Fd::Hall1::Input(5);
  Tick(position, 10);
  Fd::Hall1::Input(1);
  assert(position.Read().omega_Q15 == -32768 * 2000 / 12);
  assert(events.back().direction == -1);
  Fd::Hall1::Input(6);
  assert(!position.Read().valid);
  assert(position.Reset());
  Fd::Hall1::Input(7);
  assert(!position.Read().valid);
  position.Deinit();

  PosHall reverse({.direction = -1, .hallOrder = {3, 2, 6, 4, 5, 1}});
  sensor = &reverse;
  Fd::Hall1::Input(1);
  assert(reverse.Init());
  for (unsigned i = 0; i < 36; ++i) {
    Tick(reverse, 10);
    Fd::Hall1::Input(reverse.Settings().hallOrder[5 - (i + 1) % 6]);
  }
  assert(std::abs(reverse.Read().theta_Q31 - (Turn - Turn / 72)) <= 1);
  reverse.Deinit();
}

#elif defined(FDMC_POSITION_Encoder)
void EncoderResolution() {
  for (uint32_t cpr : {6U, 37U, 1000U, 1200U, 4096U, 5003U, 65535U, 65536U, 999983U, 1000000U}) {
    for (int8_t direction : {-1, 1}) {
      PosEncoder position({.polePairs = 1, .direction = direction, .countsPerTurn = cpr});
      sensor = &position;
      assert(position.Init() && position.Align(0));
      int64_t count = 0;
      for (int delta : {-1, 1, 32767, 32767, 2, -1, -32767, -32767, -2, -32767, -32767, 32767, 32767, 1}) {
        assert(Fd::Encoder1::Move(delta));
        position.PwmTick(Pwm_ns);
        count += direction * delta;
        const auto sample = position.Read();
        const int64_t expected = (count * Turn - (count < 0 ? cpr - 1 : 0)) / cpr;
        assert(sample.Ready() && sample.theta_Q31 == expected);
        assert(sample.eTheta_Q15 == (uint32_t(expected) & 0x7fffffff) >> 16);
        assert(Fd::Encoder1::Read() == uint16_t(count * direction));
      }
      assert(position.Reset());
      for (int delta : {1, -1, -1, 1}) {
        Fd::Encoder1::Move(delta);
        position.PwmTick(Pwm_ns);
        position.XTick(250000);
        assert(position.Read().omega_Q15 == direction * delta * 32768 * 4000 / int32_t(cpr));
      }
      position.Deinit();
    }
  }

  PosEncoder below({.polePairs = 2, .countsPerTurn = 11});
  PosEncoder above({.countsPerTurn = 1000001});
  PosEncoder empty({.velocityWindowTicks = 0});
  PosEncoder tooLong({.velocityWindowTicks = 257});
  assert(!below.Init() && !above.Init() && !empty.Init() && !tooLong.Init());

  PosEncoder boundary({.polePairs = 1, .countsPerTurn = 999983, .maxSpeed_rps = 1});
  assert(boundary.Init());
  constexpr uint32_t lastSafe = 32768ULL * 1000000000 / 999983;
  boundary.PwmTick(lastSafe);
  assert(boundary.Read().valid);
  boundary.PwmTick(lastSafe + 1);
  assert(!boundary.Read().valid);
  boundary.Deinit();
}

void EncoderLowSpeed() {
  // One count per 64 XTicks is 0.9155 rpm at 4096 counts per turn.
  for (uint16_t length : {1, 16, 64, 256}) {
    PosEncoder position({.velocityWindowTicks = length});
    assert(position.Init());
    int64_t sum = 0;
    for (int tick = 1; tick <= 256; ++tick) {
      if (tick % 64 == 0) Fd::Encoder1::Move(1);
      position.PwmTick(Pwm_ns);
      position.XTick(250000);
      const auto sample = position.Read();
      assert(sample.theta_Q31 == (tick / 64) * Turn / 4096);
      if (tick % length == 0) {
        assert(sample.speedReady);
        assert(sample.omega_Q15 == (tick % 64 ? 0 : 32000 / std::min<int>(length, 64)));
        sum += sample.omega_Q15;
      }
    }
    assert(sum * length == 256 * 500);
    position.Deinit();
  }
}

void EncoderWindow() {
  PosEncoder position({.countsPerTurn = 4096, .velocityWindowTicks = 16});
  sensor = &position;
  assert(position.Init() && position.Align(0));
  for (unsigned tick = 0; tick < 16; ++tick) {
    if (tick == 0) Fd::Encoder1::Move(1);
    position.PwmTick(Pwm_ns);
    assert(position.Read().theta_Q31 == Turn / 4096);
    position.XTick(250000);
    assert(position.Read().speedReady == (tick == 15));
  }
  assert(position.Read().omega_Q15 == 2000);
  for (unsigned tick = 0; tick < 16; ++tick) {
    for (unsigned pwm = 0; pwm < 5; ++pwm) {
      Fd::Encoder1::Move(-1);
      position.PwmTick(Pwm_ns);
      assert(position.Read().theta_Q31 == (1 - int64_t(tick * 5 + pwm + 1)) * Turn / 4096);
    }
    position.XTick(tick % 2 ? 300000 : 200000);
    if (tick < 15) assert(position.Read().omega_Q15 == 2000);
  }
  assert(position.Read().omega_Q15 == -160000);
  for (unsigned i = 0; i < 16; ++i) position.XTick(250000);
  assert(position.Read().omega_Q15 == 0);
  position.XTick(250000);
  assert(position.Reset());
  for (unsigned i = 0; i < 15; ++i) position.XTick(250000);
  assert(!position.Read().speedReady);
  position.XTick(0);
  assert(!position.Read().valid);
  position.Deinit();

  PosEncoder highRate({.countsPerTurn = 1000000, .velocityWindowTicks = 256});
  assert(highRate.Init());
  for (unsigned tick = 0; tick < 256; ++tick) {
    for (unsigned pwm = 0; pwm < 5; ++pwm) {
      Fd::Encoder1::Move(5000);
      highRate.PwmTick(Pwm_ns);
    }
    highRate.XTick(tick == 0 ? 250001 : 250000);
  }
  assert(highRate.Read().theta_Q31 == 64 * Turn / 10);
  assert(highRate.Read().omega_Q15 == 100 * 32768 - 1);
  highRate.Deinit();
}

void Encoder() {
  PosEncoder position({.polePairs = 2, .countsPerTurn = 1200, .indexReference = true});
  sensor = &position;
  assert(position.Init());
  assert(position.Read().valid && !position.Read().Ready());
  Fd::Encoder1::Move(-1);
  Tick(position, 1);
  assert(position.Read().theta_Q31 == -((Turn + 1199) / 1200));
  position.XTick(250000);
  assert(position.Read().omega_Q15 == -32768 * 4000 / 1200);
  Fd::Encoder1::Index();
  assert(position.Read().referenced && !position.Read().aligned);
  assert(position.Align(8192));
  position.SetElectricalOffset(8192);
  assert(position.Read().eTheta_Q15 == 16384);
  events.clear();
  position.SetCommutation(Notify);
  for (unsigned i = 0; i < 100; ++i) {
    Fd::Encoder1::Move(1200);
    Tick(position, 1);
  }
  assert(events.size() == 100 && events.back().direction == 1);
  Fd::Encoder1::Index();
  assert(position.Read().theta_Q31 == 100 * Turn && position.Read().MechanicalAngle() == 0);
  Fd::Encoder1::Move(-300);
  Tick(position, 1);
  assert(position.Read().eTheta_Q15 == 0 && events.back().direction == -1);
  assert(position.Reference(-Turn));
  assert(position.Read().eTheta_Q15 == 0);
  assert(position.Reference(INT64_MAX));
  Fd::Encoder1::Move(1);
  Tick(position, 1);
  assert(!position.Read().valid);
  assert(position.Reset());
  Fd::Encoder1::Move(32768);
  Tick(position, 1);
  assert(!position.Read().valid);
  assert(position.Reset());
  position.PwmTick(300000000);
  assert(!position.Read().valid);
  position.Deinit();
}

#endif
#if defined(FDMC_POSITION_Hall) || defined(FDMC_POSITION_Encoder)
void Delay() {
#if defined(FDMC_POSITION_Hall)
  PosHall position({.polePairs = 1});
#else
  PosEncoder position({.polePairs = 1, .countsPerTurn = 600});
#endif
#if defined(FDMC_POSITION_Hall) || defined(FDMC_POSITION_Encoder)
  sensor = &position;
#endif
#if defined(FDMC_POSITION_Hall)
  Fd::Hall1::Input(1);
#endif
  assert(position.Init());
#if defined(FDMC_POSITION_Encoder)
  assert(position.Align(0));
#endif
  events.clear();
  position.SetCommutation(Notify);
  assert(position.SetCommDelay(75));
  auto move = [&](int n) {
#if defined(FDMC_POSITION_Hall)
    Fd::Hall1::Input(position.Settings().hallOrder[n]);
#else
      Fd::Encoder1::Move(n * 100 + 20 - Fd::Encoder1::Read());
    Tick(position, 1);
#endif
  };
  move(1);
  Tick(position, 1);
  assert(events.empty());
  move(2);
  Tick(position, 1);
  assert(events.empty());
#if defined(FDMC_POSITION_Hall)
  SilTick::Instance().AdvanceExt(24999);
  assert(events.empty());
  SilTick::Instance().AdvanceExt(1);
  assert(events.size() == 1);
  position.PwmTick(Pwm_ns);
  SilTick::Instance().AdvanceExt(25000);
#else
  Tick(position, 1);
#endif
  assert(events.size() == 1 && events.back().sector == 2);
#if defined(FDMC_POSITION_Encoder)
  assert(events.back().delivery_ns - events.back().reference_ns == 100000);
#endif
  move(3);
  move(2);
  Tick(position, 2);
  assert(events.size() == 2 && events.back().direction == -1);
  move(3);
  position.SetCommutation(nullptr);
  Tick(position, 2);
  assert(events.size() == 2);
  position.SetCommutation(Notify);
  move(4);
  assert(position.Reset());
  Tick(position, 2);
  assert(events.size() == 2);
#if defined(FDMC_POSITION_Encoder)
  assert(position.Align(0));
#endif
  move(5);
#if defined(FDMC_POSITION_Hall)
  Fd::Hall1::Input(7);
#elif defined(FDMC_POSITION_Encoder)
  Fd::Encoder1::Move(32768);
#elif defined(FDMC_POSITION_Model)
  Sil invalid{};
  invalid.state.theta = NAN;
  position.Update(invalid);
#else
  position.PwmTick(0);
#endif
  Tick(position, 2);
  assert(!position.Read().valid && events.size() == 2);
  position.Deinit();
}

#endif
#if defined(FDMC_POSITION_Encoder)
void ConcurrentReads() {
  PosEncoder position({.polePairs = 1, .countsPerTurn = 1024});
  sensor = &position;
  assert(position.Init() && position.Align(0));
  std::atomic<bool> active{true};
  std::atomic<unsigned> samples{0};
  std::thread writer([&] {
    while (active.load()) {
      Fd::Encoder1::Move(1);
      position.PwmTick(Pwm_ns);
      ++samples;
    }
  });
  while (!samples.load()) std::this_thread::yield();
  for (unsigned i = 0; i < 10000; ++i) {
    const auto sample = position.Read();
    assert(sample.Ready() && sample.eTheta_Q15 == (sample.MechanicalAngle() >> 16));
  }
  active = false;
  writer.join();
  position.Deinit();
}

#endif
void Control() {
  Sensor position({});
#if defined(FDMC_POSITION_Hall) || defined(FDMC_POSITION_Encoder)
  sensor = &position;
#endif
#if defined(FDMC_POSITION_Hall)
  Fd::Hall1::Input(1);
#endif
  ConfigGen cfg{.maxCMag = 20, .minVBus = 30, .maxVBus = 40, .tripCMag = 60, .tripCBus = 60, .xtick_hz = 4000, .posRate = 10};
  PmsmControl motor(nullptr, cfg, position);
  motor.pTickPeriod_ns = Pwm_ns;
  assert(motor.SetModel({.flux_wb = 1, .polePairs = 6}) == PmsmErr_Ok);
  assert(motor.Init() == PmsmErr_Ok);
  for (float torque : {50.0f, -50.0f}) {
    assert(motor.SetSetpoint({torque, MechMode_Torque}) == PmsmErr_Ok);
    const auto readback = motor.GetSetpoint();
    assert(readback.mechMode == MechMode_Torque);
    assert(std::abs(readback.val - torque) <= 6.0f * PmsmControl::CScale / 32768.0f);
  }
  assert(motor.SetSetpoint({0, MechMode_Torque}) == PmsmErr_Ok);
  motor.focState.cQ_Q15 = PmsmControl::f2cs(-8.0f);
  assert(std::abs(motor.GetMechTele().torque + 48.0f) <= 6.0f * PmsmControl::CScale / 32768.0f);
  motor.focState.cQ_Q15 = 0;
  PosOpenLoop other({.polePairs = 2});
  assert(!motor.BindPosition(other));
#if !defined(FDMC_POSITION_Model)
  assert(motor.SetControlMode({McMode_Foc, MechMode_Position}) == PmsmErr_ConfigNotAllowed);
#endif
#if defined(FDMC_POSITION_Encoder)
    assert(motor.SetControlMode({McMode_Foc, MechMode_Torque}) == PmsmErr_ConfigNotAllowed);
    assert(position.Align(8192));
#endif
  assert(motor.SetControlMode({McMode_Foc, MechMode_Torque}) == PmsmErr_Ok);
  assert(!motor.BindPosition(position));
  motor.PwmLoop();
  motor.XmcLoop();
  assert(motor.state.eTheta_Q15 == position.Read().eTheta_Q15);
#if !defined(FDMC_POSITION_Model)
  assert(motor.SetSetpoint({0, MechMode_Position}) == PmsmErr_ConfigNotAllowed);
#endif
  assert(motor.SetControlMode({McMode_Idle, MechMode_Torque}) == PmsmErr_Ok);
  const auto physical = position.Read();
  assert(other.SetPolePairs(6) && other.Init());
  assert(other.Reference(physical.theta_Q31) && other.Align(physical.eTheta_Q15));
  assert(motor.BindPosition(other));
  assert(motor.SetControlMode({McMode_Foc, MechMode_Speed}) == PmsmErr_ConfigNotAllowed);
  assert(motor.SetControlMode({McMode_Foc, MechMode_Position}) == PmsmErr_ConfigNotAllowed);
  assert(motor.SetControlMode({McMode_Foc, MechMode_Torque}) == PmsmErr_Ok);
  motor.PwmLoop();
  assert(motor.state.eTheta_Q15 == physical.eTheta_Q15);
  assert(motor.SetControlMode({McMode_Idle, MechMode_Torque}) == PmsmErr_Ok);
  assert(motor.BindPosition(position));
  other.Deinit();
  assert(position.Reference(0));
#if defined(FDMC_POSITION_Hall)
  Tick(position, 2000);
#endif
#if defined(FDMC_POSITION_OpenLoop)
  assert(motor.SetControlMode({McMode_Foc, MechMode_Position}) == PmsmErr_ConfigNotAllowed);
  assert(motor.SetControlMode({McMode_Foc, MechMode_Speed}) == PmsmErr_ConfigNotAllowed);
  assert(motor.SetControlMode({McMode_Foc, MechMode_Torque}) == PmsmErr_Ok);
#else
  assert(motor.SetControlMode({McMode_Foc, MechMode_Position}) == PmsmErr_Ok);
#endif
  motor.XmcLoop();
#if defined(FDMC_POSITION_Hall)
  Fd::Hall1::Input(0);
#elif defined(FDMC_POSITION_Encoder)
  Fd::Encoder1::Move(32768);
#elif defined(FDMC_POSITION_Model)
  Sil invalid{};
  invalid.state.theta = NAN;
  position.Update(invalid);
#else
  position.PwmTick(0);
#endif
  motor.PwmLoop();
  assert(motor.control.mcMode == McMode_Idle && MC3P1.sectorLast == FdMc3pSector_Float);
  position.Deinit();
}

#if defined(FDMC_POSITION_Hall) || defined(FDMC_POSITION_Encoder)
void Simulation(double speed) {
  Sensor position({});
  sensor = &position;
  Sil motor{};
  motor.param.motor_pp = 6;
  motor.param.motor_Rs = 0.25;
  motor.param.motor_Ls = 0.0008;
  motor.param.motor_Ms = 0.0008 / 3;
  motor.param.motor_J = 8e-5;
  motor.param.load_J = 1e-3;
  motor.param.inv_Ron = 0.008;
  motor.param.inv_pwm_freq = 20000;
  motor.param.dPsim_dTheta = [](double, double* d) { d[0] = d[1] = d[2] = 0; };
  motor.state.omega = speed * 2 * M_PI;
  Sil::Input input{.dt = 0.00005, .duty = {0.5, 0.5, 0.5}, .drive = {1, 1, 1}, .vcc = 36};
  SilPosition virtualSensor;
  virtualSensor.Update(position, motor);
  assert(position.Init());
  virtualSensor.Seed(position, motor);
  double maxPosition = 0, maxPhase = 0, maxVelocity = 0;
#if defined(FDMC_POSITION_Hall)
  int lastEdge = 0;
  hallEdges = 0;
#endif
  for (int i = 1; i <= 10000; ++i) {
    SilTick::Instance().AdvanceExt(Pwm_ns);
    motor.step(input);
    virtualSensor.Update(position, motor);
#if defined(FDMC_POSITION_Hall)
    if (hallEdges) {
      assert(hallEdges == 1);
      assert(hallElapsedUs == (lastEdge ? (i - lastEdge) * Pwm_ns / 1000 : FdHall_UnknownInterval));
      lastEdge = i;
      hallEdges = 0;
    }
#endif
    position.PwmTick(Pwm_ns);
    if (i % 5 == 0) position.XTick(250000);
    auto value = position.Read();
    assert(value.Ready());
    if (i < 1000 || i % 5) continue;
    const double turns = motor.state.theta / (2 * M_PI);
    maxPosition = std::max(maxPosition, std::abs(value.theta_Q31 / double(Turn) - turns));
    maxPhase = std::max(maxPhase, std::abs(std::remainder(value.eTheta_Q15 / 32768.0 - 6 * turns, 1.0)));
    maxVelocity = std::max(maxVelocity, std::abs(value.omega_Q15 / 32768.0 - motor.state.omega / (2 * M_PI)));
  }
  std::printf("%s %.0f rps, max position %.7f turns, phase %.7f turns, velocity %.5f rps\n",
              position.Read().aligned ? "Position" : "Invalid", speed, maxPosition, maxPhase, maxVelocity);
#if defined(FDMC_POSITION_Hall)
  assert(lastEdge > 0);
#endif
  assert(maxPosition < 0.02 && maxPhase < 0.02 && maxVelocity < 2);
  position.Deinit();
}
#elif defined(FDMC_POSITION_Model)
void Model() {
  PosModel position;
  Sil motor{};
  motor.param.motor_pp = 6;
  motor.param.motor_rotorOffset = M_PI / 2;
  motor.state.theta = -2.25 * 2 * M_PI;
  motor.state.omega = -3 * 2 * M_PI;
  assert(position.Init());
  position.Update(motor);
  auto sample = position.Read();
  assert(sample.Ready() && sample.measured && sample.referenced && sample.speedReady);
  assert(sample.theta_Q31 == -9 * Turn / 4 && sample.eTheta_Q15 == 24576);
  assert(sample.omega_Q15 == -3 * 32768);
  motor.state.theta = 4.125 * 2 * M_PI;
  motor.state.omega = 0;
  position.Update(motor);
  sample = position.Read();
  assert(sample.theta_Q31 == 33 * Turn / 8 && sample.eTheta_Q15 == 0 && sample.omega_Q15 == 0);
  motor.state.theta = NAN;
  position.Update(motor);
  assert(!position.Read().valid);
  position.Deinit();
}
#else
void OpenLoop() {
  PosOpenLoop position({.polePairs = 3, .mechanicalOffset_Q31 = -Turn});
  PosDriver& common = position;
  assert(common.Init());
  assert(common.Read().Ready() && !common.Read().measured && common.Read().speedReady);
  Tick(common, 10);
  assert(common.Read().theta_Q31 == -Turn);
  position.SetVelocity(32768);
  common.PwmTick(250000000);
  assert(common.Read().theta_Q31 == -3 * Turn / 4 && common.Read().eTheta_Q15 == 24576);
  const auto before = common.Read();
  position.SetVelocity(-65536);
  assert(common.Read().theta_Q31 == before.theta_Q31 && common.Read().eTheta_Q15 == before.eTheta_Q15);
  common.PwmTick(750000000);
  assert(common.Read().theta_Q31 == -9 * Turn / 4 && common.Read().eTheta_Q15 == 8192);
  assert(common.Reference(5 * Turn) && common.Align(8192));
  position.SetVelocity(0);
  Tick(common, 1);
  assert(common.Read().theta_Q31 == 5 * Turn && common.Read().eTheta_Q15 == 8192);
  assert(common.SetPolePairs(7) && common.Reference(0) && common.Align(0));
  position.SetVelocity(1);
  int64_t total = 0;
  for (int i = 0; i < 1000000; ++i) {
    const uint32_t period = 40001 + i % 20000;
    total += period;
    common.PwmTick(period);
  }
  assert(common.Read().theta_Q31 == total * 65536 / 1000000000);
  position.SetVelocity(-1);
  for (int i = 0; i < 1000000; ++i) common.PwmTick(40001 + i % 20000);
  assert(common.Read().theta_Q31 == 0 && common.Read().eTheta_Q15 == 0);
  assert(common.Reference(INT64_MAX));
  position.SetVelocity(INT32_MAX);
  common.PwmTick(UINT32_MAX);
  assert(!common.Read().valid);
  common.Deinit();
}
#endif
}

int main() {
  SilTick::Init(SilTick::Mode::EXTERNAL);
#if defined(FDMC_POSITION_Hall)
  Configuration();
  Hall();
#elif defined(FDMC_POSITION_Encoder)
  Configuration();
  Encoder();
  EncoderResolution();
  EncoderWindow();
  EncoderLowSpeed();
  ConcurrentReads();
#elif defined(FDMC_POSITION_Model)
  Model();
#else
  OpenLoop();
#endif
  Control();
#if defined(FDMC_POSITION_Hall) || defined(FDMC_POSITION_Encoder)
  Delay();
  Simulation(10);
  Simulation(-30);
#endif
  std::printf("Position size %zu bytes\n", sizeof(Sensor));
}

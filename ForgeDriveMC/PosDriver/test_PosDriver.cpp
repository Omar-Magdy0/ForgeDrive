#include "PosDriverSIL.h"
#include "PmsmControl.h"
#include <algorithm>
#include <atomic>
#include <cassert>
#include <cmath>
#include <cstdio>
#include <thread>
#include <vector>

namespace {
using Source = PosDriver::Source;
constexpr int64_t Turn = 1LL << 31;
constexpr uint32_t Pwm_ns = 50000;
PosDriver* sensor;
std::vector<PosDriver::Commutation> events;
void Notify(void*, PosDriver::Commutation event) { events.push_back(event); }

void Tick(PosDriver& position, unsigned count) {
  for (unsigned i = 0; i < count; ++i) position.PwmTick(Pwm_ns);
}
}

void FdHallInst_Event(Hall1, OnChange)(uint8_t previous, uint8_t current) { sensor->HallChange(previous, current); }
void FdEncoderInst_Event(Encoder1, OnIndex)(uint16_t count) { sensor->Index(count); }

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
void Configuration() {
  PosDriver invalidMap({.hallOrder = {1, 1, 4, 6, 2, 3}});
  assert(!invalidMap.Init());
  PosDriver invalidEncoder({.source = Source::Encoder, .countsPerTurn = 0});
  assert(!invalidEncoder.Init());
  PosDriver position({.source = Source::Encoder, .direction = -1, .mechanicalOffset_Q31 = Turn});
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

void Hall() {
  PosDriver position({.polePairs = 2, .timeout_us = 10000});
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
  Fd::Hall1::Input(4);
  assert(!position.Read().valid);
  assert(position.Reset());
  Fd::Hall1::Input(7);
  assert(!position.Read().valid);
  position.Deinit();

  PosDriver reverse({.direction = -1, .hallOrder = {3, 2, 6, 4, 5, 1}});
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

void Encoder() {
  PosDriver position({.source = Source::Encoder, .polePairs = 2, .countsPerTurn = 1200, .indexReference = true});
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

void Delay(Source source) {
  PosDriver position({.source = source, .polePairs = 1, .countsPerTurn = 600});
  sensor = &position;
  Fd::Hall1::Input(1);
  assert(position.Init());
  if (source == Source::Encoder) assert(position.Align(0));
  events.clear();
  position.SetCommutation(Notify);
  position.SetCommDelay(75);
  auto move = [&](int n) {
    if (source == Source::Hall) Fd::Hall1::Input(position.Settings().hallOrder[n]);
    else {
      Fd::Encoder1::Move(n * 100 + 20 - Fd::Encoder1::Read());
      Tick(position, 1);
    }
  };
  move(1);
  Tick(position, 1);
  assert(events.empty());
  move(2);
  Tick(position, 1);
  assert(events.empty());
  Tick(position, 1);
  assert(events.size() == 1 && events.back().sector == 2);
  assert(events.back().delivery_ns - events.back().reference_ns == 100000);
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
  if (source == Source::Encoder) assert(position.Align(0));
  move(5);
  if (source == Source::Hall) Fd::Hall1::Input(7);
  else Fd::Encoder1::Move(32768);
  Tick(position, 2);
  assert(!position.Read().valid && events.size() == 2);
  position.Deinit();
}

void ConcurrentReads() {
  PosDriver position({.source = Source::Encoder, .polePairs = 1, .countsPerTurn = 1024});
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

void Control(Source source) {
  PosDriver position({.source = source});
  sensor = &position;
  Fd::Hall1::Input(1);
  ConfigGen cfg{.maxCMag = 20, .minVBus = 30, .maxVBus = 40, .tripCMag = 60, .tripCBus = 60, .xtick_hz = 4000, .posRate = 10};
  PmsmControl motor(nullptr, cfg, position);
  motor.pTickPeriod_ns = Pwm_ns;
  assert(motor.SetModel({.polePairs = 6}) == PmsmErr_Ok);
  assert(motor.Init() == PmsmErr_Ok);
  assert(motor.SetControlMode({McMode_Foc, MechMode_Position}) == PmsmErr_ConfigNotAllowed);
  if (source == Source::Encoder) {
    assert(motor.SetControlMode({McMode_Foc, MechMode_Torque}) == PmsmErr_ConfigNotAllowed);
    assert(position.Align(8192));
  }
  assert(motor.SetControlMode({McMode_Foc, MechMode_Torque}) == PmsmErr_Ok);
  motor.PwmLoop();
  motor.XmcLoop();
  assert(motor.state.eTheta_Q15 == position.Read().eTheta_Q15);
  assert(motor.SetSetpoint({0, MechMode_Position}) == PmsmErr_ConfigNotAllowed);
  assert(motor.SetControlMode({McMode_Idle, MechMode_Torque}) == PmsmErr_Ok);
  assert(position.Reference(0));
  if (source == Source::Hall) Tick(position, 2000);
  assert(motor.SetControlMode({McMode_Foc, MechMode_Position}) == PmsmErr_Ok);
  motor.XmcLoop();
  if (source == Source::Hall) Fd::Hall1::Input(0);
  else Fd::Encoder1::Move(32768);
  motor.PwmLoop();
  assert(motor.control.mcMode == McMode_Idle && MC3P1.sectorLast == FdMc3pSector_Float);
  position.Deinit();
}

void Simulation(Source source, double speed) {
  PosDriver position({.source = source});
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
  for (int i = 1; i <= 10000; ++i) {
    motor.step(input);
    virtualSensor.Update(position, motor);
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
              source == Source::Hall ? "Hall" : "Encoder", speed, maxPosition, maxPhase, maxVelocity);
  assert(maxPosition < 0.02 && maxPhase < 0.02 && maxVelocity < 2);
  position.Deinit();
}
}

int main() {
  Configuration();
  Hall();
  Encoder();
  ConcurrentReads();
  for (auto source : {Source::Hall, Source::Encoder}) {
    Delay(source);
    Control(source);
    Simulation(source, 10);
    Simulation(source, -30);
  }
  std::printf("PosDriver size %zu bytes\n", sizeof(PosDriver));
}

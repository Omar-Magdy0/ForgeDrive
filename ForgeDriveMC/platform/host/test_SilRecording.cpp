#include "SilLogger.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <thread>
namespace {
void Check(bool condition) {
  if (!condition) std::abort();
}
} // namespace
int main() {
  Sil   model{};
  auto& p             = model.param;
  p.motor_pp          = 6;
  p.motor_Rs          = 0.25;
  p.motor_Ls          = 0.0008;
  p.motor_Lm          = 0.0002;
  p.motor_Ms          = p.motor_Ls / 3;
  p.motor_fluxLinkage = 0.025;
  p.motor_J           = 8e-5;
  p.motor_B           = 0.01;
  p.motor_rotorOffset = 0.1;
  p.load_J            = 0.001;
  p.load_B            = 0.002;
  p.inv_Ron           = 0.008;
  p.inv_Roff          = 1e6;
  p.inv_pwm_freq      = 20000;
  p.dPsim_dTheta      = [](double theta, double* derivative) {
    for (int i = 0; i < 3; ++i) derivative[i] = -0.025 * std::sin(theta - i * 2 * M_PI / 3);
  };
  Sil::Input input{.dt = 0.00005, .duty = {0.6, 0.4, 0.5}, .drive = {1, 1, 1}, .vcc = 36, .load_torque = 0.01};
  Check(!SilLogger::Start("missing-directory/invalid.h5"));
  Check(!SilLogger::Error().empty());
  for (int session = 0; session < 2; ++session) {
    const auto name = std::to_string(session);
    Check(SilLogger::Start(name + ".h5"));
    Check(SilLogger::Active());
    Check(!SilLogger::Start("unexpected.h5"));
    std::ofstream reference(name + ".csv");
    Check(reference.good());
    reference << std::setprecision(17);
    const int count = session == 0 ? 2053 : 7;
    for (int i = 0; i < count; ++i) {
      if (i == 512) std::this_thread::sleep_for(std::chrono::milliseconds(10));
      if (i == 1100) model.state = {};
      if (i == 1500) input.dt = 0.000025;
      model.step(input);
      SilLogger::Capture(model, input);
      const auto& s = model.state;
      reference << std::llround(s.time * 1e9);
      const auto triple = [&](const double* v) {
        for (int j = 0; j < 3; ++j) reference << ',' << v[j];
      };
      triple(s.ip);
      triple(s.vp);
      reference << ',' << s.vn;
      triple(s.vinv);
      triple(s.rinv);
      triple(s.Lself);
      triple(s.Lmut);
      triple(s.dPsim_dTheta);
      reference << ',' << s.theta << ',' << s.omega << ',' << s.alignment_torque << ',' << s.reluctance_torque << ',' << input.load_torque << '\n';
    }
    Check(SilLogger::Stop());
    Check(SilLogger::Stop());
    Check(!SilLogger::Active());
    Check(SilLogger::Dropped() == 0);
    Check(SilLogger::Error().empty());
    input.vcc = 24;
  }
  Check(!SilLogger::Start("0.h5"));
  Check(SilLogger::Start("invalid.h5"));
  SilLogger::Capture(model, input);
  model.state.time = NAN;
  SilLogger::Capture(model, input);
  SilLogger::Poll();
  Check(!SilLogger::Active());
  Check(!SilLogger::Stop());
  Check(!SilLogger::Error().empty());
  Check(SilLogger::Start("shutdown.h5"));
  model.state = {};
  std::atomic<bool>     running{true};
  std::atomic<unsigned> steps{0};
  std::thread           producer([&] {
    while (running) {
      model.step(input);
      SilLogger::Capture(model, input);
      ++steps;
    }
  });
  while (steps < 1025) std::this_thread::yield();
  Check(SilLogger::Stop());
  running = false;
  producer.join();
  Check(SilLogger::Start("empty.h5"));
  Check(SilLogger::Stop());
}

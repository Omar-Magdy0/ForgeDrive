#include "SilScope.h"
#include "sil.h"
#include "util/rtplot/RtPlotImGui.h"
#include <cassert>
#include <cmath>
#include <implot.h>
namespace {
void Draw(RtPlot::Scope& scope) {
  ImGui::NewFrame();
  ImGui::SetNextWindowSize({1000, 900});
  ImGui::Begin("SIL test");
  scope.Draw();
  ImGui::End();
  ImGui::Render();
}
void CheckSignals() {
  Sil model{};
  model.state.time        = 0.000125;
  model.state.ip[0]       = 2;
  model.state.ip[1]       = -1;
  model.state.ip[2]       = -1;
  model.state.vp[0]       = 9;
  model.state.vp[1]       = 3;
  model.state.vp[2]       = 0;
  model.state.vn          = 4;
  model.state.vp_filt[0]  = 7;
  model.state.vn_filt     = 2;
  model.state.dPsim_dt[2] = 1.5;
  model.state.torque_sp   = 0.2;
  SilScope source;
  source.Capture(model, 0.000025);
  RtPlot::Frame frame;
  assert(source.plot.Update(frame));
  assert(frame.endUs == 125);
  assert(frame.traces.size() == SilScope::Count);
  for (const auto& trace : frame.traces) assert(trace.size() == 1 && trace.front().timeUs == 125);
  const auto value = [&](SilScope::SignalId id) { return frame.traces[id].front().value; };
  assert(value(SilScope::Ia) == 2 && value(SilScope::Id) == 2 && value(SilScope::IBeta) == 0);
  assert(value(SilScope::Va) == 9 && value(SilScope::Vab) == 6 && value(SilScope::Vca) == -9);
  assert(value(SilScope::Van) == 5 && value(SilScope::VanFiltered) == 5);
  assert(value(SilScope::EmfC) == 1.5 && value(SilScope::Torque) == 0.2);
  assert(std::abs(value(SilScope::VAlpha) - 5) < 1e-5 && std::abs(value(SilScope::Vq) - std::sqrt(3.0)) < 1e-5);
}
void CheckSimulation() {
  Sil model{};
  model.param.motor_pp     = 6;
  model.param.motor_Rs     = 0.25;
  model.param.motor_Ls     = 0.0008;
  model.param.motor_Ms     = 0.0008 / 3;
  model.param.motor_J      = 8e-5;
  model.param.load_J       = 1e-3;
  model.param.inv_Ron      = 0.008;
  model.param.inv_pwm_freq = 20000;
  model.param.dPsim_dTheta = [](double, double* derivative) { derivative[0] = derivative[1] = derivative[2] = 0; };
  Sil::Input    input{.dt = 0.00005, .duty = {0.5, 0.5, 0.5}, .drive = {1, 1, 1}, .vcc = 36};
  SilScope      source;
  RtPlot::Scope scope(source.plot, 3);
  const auto    step = [&](int steps) {
    for (int i = 0; i < steps; ++i) {
      model.step(input);
      source.Capture(model, input.dt);
    }
  };
  const auto publish = [&] {
    assert(source.plot.Publish());
    Draw(scope);
  };
  publish();
  assert(scope.Snapshot().traces[SilScope::Ia].empty());
  step(1000);
  publish();
  assert(scope.Snapshot().endUs == 50000);
  scope.SetRunning(false);
  const auto paused = scope.VisibleRange(0);
  scope.SetVertical(0, 0, {-2, 2});
  step(1000);
  publish();
  assert(scope.Snapshot().endUs == 50000);
  assert(source.GetSummary().time == model.state.time);
  assert(std::abs(model.state.time - 0.1) < 1e-9);
  scope.SetRunning(true);
  assert(scope.VisibleRange(0).max == paused.max);
  Draw(scope);
  assert(scope.Snapshot().endUs == 100000);
  assert(scope.VisibleRange(0).max == 100000);
  RtPlot::Settings settings{.mode = RtPlot::Mode::Normal, .level = 1, .preUs = 100, .postUs = 100};
  scope.SetTrigger(settings);
  assert(!source.plot.Publish());
  step(1);
  input.duty[0] = 1;
  step(10);
  publish();
  assert(scope.Snapshot().triggerUs.has_value());
  assert(scope.Snapshot().endUs == *scope.Snapshot().triggerUs + 100);
  settings.mode  = RtPlot::Mode::Auto;
  settings.level = 1000;
  scope.SetTrigger(settings);
  assert(!source.plot.Publish());
  step(5);
  assert(!source.plot.Publish());
  step(9995);
  assert(source.plot.Publish());
  Draw(scope);
  assert(!scope.Snapshot().triggerUs);
  assert(scope.Snapshot().endUs == 600550);
  input.dt = 0.0001;
  step(1);
  assert(source.GetSummary().epoch == 1);
  scope.Clear();
  assert(scope.Snapshot().traces.empty());
  std::vector<RtPlot::Sample> history;
  source.plot.Read(SilScope::Ia, 0, 1000000, history);
  assert(history.size() == 1 && history.front().timeUs == 600650);
  model.state = {};
  step(1);
  assert(source.GetSummary().epoch == 2);
  source.plot.Read(SilScope::Ia, 0, 1000000, history);
  assert(history.size() == 1 && history.front().timeUs == 100);
}
} // namespace
int main() {
  ImGui::CreateContext();
  ImPlot::CreateContext();
  auto& io         = ImGui::GetIO();
  io.IniFilename   = nullptr;
  io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
  io.DisplaySize   = {1200, 1000};
  unsigned char* pixels;
  int            width, height;
  io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
  CheckSignals();
  CheckSimulation();
  ImPlot::DestroyContext();
  ImGui::DestroyContext();
}

#include "SilGui.h"
#include "SilScope.h"
#include "sil.h"
#include "util/rtplot/RtPlotImGui.h"
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <implot.h>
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
  ImGui::CreateContext();
  ImPlot::CreateContext();
  auto& io       = ImGui::GetIO();
  io.IniFilename = nullptr;
  io.BackendFlags |= ImGuiBackendFlags_RendererHasVtxOffset;
  io.DisplaySize = {1200, 1000};
  unsigned char* pixels;
  int            width, height;
  io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
  SilScope          source;
  RtPlot::Recording recording(source.plot);
  RtPlot::Scope     scope(recording, 3, {.preUs = 4000, .decimation = 4});
  const auto        draw = [&] {
    ImGui::NewFrame();
    ImGui::SetNextWindowSize({1200, 1000});
    ImGui::Begin("SIL");
    ImGui::PushID(&scope);
    ImGui::OpenPopup("Recording");
    ImGui::PopID();
    scope.Draw();
    ImGui::End();
    ImGui::Render();
  };
  std::vector<bool> selected(SilScope::Count);
  selected[SilScope::Ia] = selected[SilScope::Va] = selected[SilScope::Torque] = true;
  Check(!recording.Start("none.h5", std::vector<bool>(SilScope::Count)));
  Check(!recording.Start("missing-directory/invalid.h5", selected));
  Check(!recording.Error().empty());
  Check(recording.Start("continuous.h5", selected));
  Check(!recording.Start("unexpected.h5", selected));
  std::ofstream reference("reference.csv");
  Check(reference.good());
  reference << std::setprecision(17);
  const auto step = [&](int count) {
    for (int i = 0; i < count; ++i) {
      model.step(input);
      source.Capture(model, input.dt);
      const auto& s = model.state;
      reference << std::llround(s.time * 1e6) << ',' << s.ip[0] << ',' << s.vp[0] << ',' << s.torque_sp << '\n';
    }
  };
  step(1000);
  Check(source.plot.Publish());
  draw();
  scope.SetRunning(false);
  Check(scope.SaveLayout("layout.json"));
  const auto column = scope.AddColumn();
  scope.MovePlot(0, column, 0);
  Check(scope.LoadLayout("layout.json"));
  Check(recording.Active());
  step(1053);
  Check(source.plot.Publish());
  draw();
  Check(scope.Snapshot().traces[0].size() == 250);
  Check(scope.ExportCapture("window.h5", selected));
  Check(!recording.Export("outside.h5", selected, scope.Snapshot(), {200000, 300000}));
  Check(!std::ifstream("outside.h5").good());
  Check(recording.Active() && recording.Duration() > 0);
  scope.SetRunning(true);
  draw();
  Check(scope.Snapshot().endUs > 50000);
  model.state = {};
  step(7);
  Check(recording.Stop() && recording.Dropped() == 0);
  Check(!recording.Start("continuous.h5", selected));
  Check(recording.Start("second.h5", selected));
  step(3);
  Check(recording.Stop());
  Check(recording.Stop());
  reference.close();
  RtPlot::Plot      trigger({{"A", "V", 8}, {"B", "A", 8}}, RtPlot::Delivery::Shared);
  RtPlot::Recording capture(trigger);
  RtPlot::Scope     held(capture, 1, {.mode = RtPlot::Mode::Single, .level = 1, .preUs = 2, .postUs = 2});
  for (int i = 0; i < 20; ++i) {
    double row[] = {i < 3 ? 0. : 2., double(i)};
    Check(trigger.PushRow(i, row, 2));
    if (i == 3) {
      Check(!trigger.Publish());
      Check(held.ExportCapture("partial.h5", {true, true}));
      Check(std::ifstream("partial.h5").good());
    }
  }
  Check(trigger.Publish());
  ImGui::NewFrame();
  ImGui::Begin("Held");
  held.Draw();
  ImGui::End();
  ImGui::Render();
  Check(held.Snapshot().triggerUs == 3);
  Check(held.VisibleRange(0).min == 1 && held.VisibleRange(0).max == 5);
  Check(held.ExportCapture("trigger.h5", {false, true}));
  Check(held.ExportCapture("trigger.h5", {true, false}));
  Check(capture.Start("live.h5", {true, true}));
  Check(held.ExportCapture("live.h5", {false, true}));
  Check(capture.Stop());
  // Exercise the actual button with an occupied default destination.
  Check(capture.Start("signals.h5", {true, true}));
  Check(capture.Stop());
  const auto drawHeld = [&] {
    ImGui::NewFrame();
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize({900, 600});
    ImGui::Begin("Trigger export", nullptr, ImGuiWindowFlags_NoTitleBar);
    ImGui::PushID(&held);
    ImGui::OpenPopup("Recording");
    ImGui::PopID();
    const auto origin = ImGui::GetCursorScreenPos();
    held.Draw();
    ImGui::End();
    ImGui::Render();
    return origin;
  };
  const auto origin = drawHeld();
  const float x = origin.x + ImGui::CalcTextSize("Start recording").x + 2 * ImGui::GetStyle().FramePadding.x + ImGui::GetStyle().ItemSpacing.x + 15;
  const float y = origin.y + 2.5f * ImGui::GetFrameHeightWithSpacing() + ImGui::GetTextLineHeightWithSpacing();
  io.AddMousePosEvent(x, y);
  drawHeld();
  io.AddMouseButtonEvent(0, true);
  drawHeld();
  io.AddMouseButtonEvent(0, false);
  drawHeld();
  Check(std::ifstream("signals-1.h5").good());
  RtPlot::Plot      independent({{"voltage/1", "V", 8}, {"current", "A", 8}});
  RtPlot::Recording streams(independent);
  Check(streams.Start("independent.h5", {true, true}));
  RtPlot::Sample samples[] = {{2, 1}, {3, 2, true}, {5, 3}};
  Check(independent.Push(0, samples, 3));
  Check(!independent.Push(0, {4, 10}));
  Check(independent.Push(1, {7, 8}));
  Check(streams.Stop());
  Check(streams.Start("overflow.h5", {true, false}));
  Check(independent.Push(0, {INT64_MAX, 10}));
  streams.Poll();
  Check(!streams.Active());
  while (streams.Finalizing()) {
    std::this_thread::yield();
    streams.Poll();
  }
  Check(!streams.Active() && !streams.Error().empty());
  Check(recording.Start("shutdown.h5", selected));
  std::atomic<bool>     running{true};
  std::atomic<unsigned> steps{0};
  std::thread           producer([&] {
    while (running) {
      model.step(input);
      source.Capture(model, input.dt);
      ++steps;
    }
  });
  while (steps < 1025) std::this_thread::yield();
  Check(recording.Stop());
  running = false;
  producer.join();
  // Exercise the application's dashboard and shutdown path in the same headless context.
  SilGuiInit();
  silScope.Capture(model, input.dt);
  silScope.plot.Publish();
  ImGui::NewFrame();
  SilGuiRender();
  ImGui::Render();
  SilGuiShutdown();
  ImPlot::DestroyContext();
  ImGui::DestroyContext();
}

#include "SilGui.h"
#include "SilScope.h"

#include "util/rtplot/RtPlotImGui.h"
#ifdef FD_SIL_HDF
#include "SilLogger.h"
#include <ImGuiFileDialog.h>
#endif
#include <cmath>
#include <cstdio>

namespace {
RtPlot::Scope& DashboardScope() {
  static RtPlot::Scope scope(silScope.plot, 3,
                             {.mode = RtPlot::Mode::Auto, .source = SilScope::Ia, .level = 2, .hysteresis = 1, .preUs = 10000, .postUs = 40000});
  return scope;
}
void DrawLogger() {
#ifndef FD_SIL_HDF
  ImGui::TextDisabled("HDF5 recording unavailable");
#else
  SilLogger::Poll();
  static ImGuiFileDialog fileDialog;
  ImGui::Text("Logger");
  static char log_path[512] = "./sil_log.h5";
  ImGui::InputText("##path", log_path, sizeof(log_path));
  ImGui::BeginDisabled(SilLogger::Active());
  if (ImGui::Button("Save")) {
    IGFD::FileDialogConfig config;
    config.path          = ".";       // Start directory
    config.fileName      = "sil_log"; // Default filename
    config.flags         = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_ConfirmOverwrite;
    config.sidePaneWidth = 600;
    // Set dialog size
    fileDialog.OpenDialog("ChooseFileDlgKey", "Choose HDF5 Save Location",
                          ".h5", // Filter for .h5 files
                          config);
  }
  ImGui::EndDisabled();
  ImGui::SameLine();
  if (ImGui::Button("Stop")) SilLogger::Stop();
  ImGui::SameLine();
  ImGui::ColorButton("##log_status", SilLogger::Active() ? ImVec4(0, 1, 0, 1) : ImVec4(1, 0, 0, 1),
                     ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop);
  if (ImGui::IsItemHovered()) { ImGui::SetTooltip(SilLogger::Active() ? "Logging active" : "Logging stopped"); }
  // Display dialog
  if (fileDialog.Display("ChooseFileDlgKey")) {
    if (fileDialog.IsOk()) {
      std::string filePathName = fileDialog.GetFilePathName();
      if (SilLogger::Start(filePathName, true)) std::snprintf(log_path, sizeof(log_path), "%s", filePathName.c_str());
    }
    fileDialog.Close();
  }
  ImGui::Text("Dropped rows: %llu", static_cast<unsigned long long>(SilLogger::Dropped()));
  const auto& error = SilLogger::Error();
  if (!error.empty()) ImGui::TextWrapped("%s", error.c_str());
#endif
}
inline void DrawRotationIndicator(ImDrawList* draw_list, float omega_rad_s, const ImVec2& pos, float size = 80.0f) {
  static float  angle     = 0;
  static double last_time = ImGui::GetTime();
  ImGui::Dummy(ImVec2(size, size + 20));
  // Update angle
  double current_time = ImGui::GetTime();
  float  dt           = current_time - last_time;
  last_time           = current_time;
  // 1/100 of actual speed for display
  float rpm         = omega_rad_s * 60.0f / (2.0f * M_PI);
  float display_rpm = rpm / 20.0; // 1/20 speed
  float delta_angle = display_rpm * 360.0f * dt / 60.0f;
  angle             = fmod(angle + delta_angle, 360.0f);
  ImVec2 center(pos.x + size / 2, pos.y + size / 2);
  // Draw circle
  draw_list->AddCircle(center, size / 2, IM_COL32(150, 150, 150, 255), 0, 2.0f);
  // Draw arrow
  float  rad          = angle * M_PI / 180.0f;
  float  arrow_length = size / 2 * 0.9f;
  ImVec2 tip(center.x + arrow_length * cos(rad), center.y + arrow_length * sin(rad));
  // Arrow line
  draw_list->AddLine(center, tip, IM_COL32(255, 100, 100, 255), 3.0f);
  // Center dot
  draw_list->AddCircleFilled(center, 4, IM_COL32(255, 255, 255, 255));
}
// ---------- Summary ----------
static void DrawSummary(const SilScope::Summary& summary) {
  float indicator_width = 80;
  ImGui::Text("Phase Current: %.2f A", summary.rmsCurrent);
  ImGui::Text("Phase Voltage: %.2f V", summary.rmsVoltage);
  ImGui::Text("Electrical Power: %.2f W", summary.electricalPower);
  ImGui::Text("Torque: %.2f N.m", summary.torque);
  ImGui::Text("Speed: %.2f rpm", summary.omega * 60 / (2 * M_PI));
  ImGui::Text("Mechanical Power: %.2f W", summary.mechanicalPower);
  ImGui::Text("Efficiency: %.2f %%", summary.electricalPower != 0 ? 100 * summary.mechanicalPower / summary.electricalPower : 0);
  ImGui::Separator();
  // Get the ImDrawList for current window
  ImDrawList* draw_list = ImGui::GetWindowDrawList();
  // Get cursor position (where next element will be placed)
  ImVec2 cursor_pos  = ImGui::GetCursorScreenPos();
  cursor_pos.x      += 10;
  cursor_pos.y      += 10;
  DrawRotationIndicator(draw_list, summary.omega, cursor_pos, indicator_width);
  double revs  = std::trunc(summary.theta / (2.0 * M_PI));
  float  angle = fmod(summary.theta, 2.0f * M_PI) * (180.0f / (float)M_PI);
  ImGui::Text("Revs: %.0f", revs);
  ImGui::Text("Angle: %.2f°", angle);
}
} // namespace
void SilGuiInit() {
  auto&        scope    = DashboardScope();
  const ImVec4 colors[] = {{0.95f, 0.20f, 0.20f, 1}, {0.20f, 0.50f, 1, 1}, {1, 0.80f, 0.15f, 1}};
  for (std::size_t id = 0; id < SilScope::Count; ++id) {
    auto channel    = scope.GetChannel(id);
    channel.panel   = id < SilScope::Va ? 0 : id < SilScope::Torque ? 1 : 2;
    channel.visible = id <= SilScope::Ic || (id >= SilScope::Van && id <= SilScope::Vcn) || id == SilScope::Torque;
    if (id <= SilScope::Ic) channel.color = colors[id];
    if (id >= SilScope::Van && id <= SilScope::Vcn) channel.color = colors[id - SilScope::Van];
    scope.SetChannel(id, channel);
  }
  scope.SetVertical(0, 0, {-20, 20});
  scope.SetVertical(1, 0, {-20, 20});
  scope.SetVertical(2, 0, {-2, 2});
}
void SilGuiRender() {
  const auto         summary = silScope.GetSummary();
  auto&              scope   = DashboardScope();
  static std::size_t epoch   = 0;
  if (epoch != summary.epoch) {
    scope.Clear();
    epoch = summary.epoch;
  }
  ImGui::SetNextWindowPos({0, 0});
  ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
  ImGui::Begin("SIL Dashboard", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove);
  ImGui::BeginChild("Dashboard", {300, 0}, ImGuiChildFlags_Borders);
  ImGui::Text("Sample Time: %.2f us", summary.dt * 1e6);
  ImGui::Text("Stored interval: %.2f us", summary.dt * 1e6 * scope.Trigger().decimation);
  ImGui::Text("SIL Time: %.3f s", summary.time);
  ImGui::Separator();
  DrawSummary(summary);
  ImGui::Separator();
  DrawLogger();
  ImGui::EndChild();
  ImGui::SameLine();
  ImGui::BeginChild("Plots");
  scope.Draw();
  ImGui::EndChild();
  ImGui::End();
}

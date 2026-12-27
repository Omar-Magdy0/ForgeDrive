#include "RtPlotImGui.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <implot.h>
#ifdef FD_RTPLOT_HDF
#include <ImGuiFileDialog.h>
#include <filesystem>
#endif
#include <stdexcept>
namespace RtPlot {
namespace {
bool Valid(Range range) { return range.min < range.max && std::isfinite(range.max - range.min); }
bool Changed(Range a, Range b) { return a.min != b.min || a.max != b.max; }
struct DisplayTrace {
  const Point* points;
  double       originUs;
  double       unitUs;
};
ImPlotPoint GetPoint(int index, void* data) {
  const auto& trace = *static_cast<const DisplayTrace*>(data);
  const auto& point = trace.points[index];
  return {(point.timeUs - trace.originUs) / trace.unitUs, point.value};
}
int FormatElapsed(double value, char* buffer, int size, void*) {
  const int length = std::snprintf(buffer, size, "%.6f", value);
  if (length < 0 || length >= size) return 0;
  int end = length;
  while (end && buffer[end - 1] == '0') --end;
  if (end && buffer[end - 1] == '.') --end;
  buffer[end] = 0;
  return end;
}
} // namespace
Scope::Scope(Plot& plot, std::size_t count, Settings settings) : plot(plot), panels(count), channels(plot.Signals().size()), traces(channels.size()) {
  if (!count) throw std::invalid_argument("empty panel list");
  for (std::size_t id = 0; id < channels.size(); ++id) {
    const auto& signal  = plot.Signals()[id];
    auto&       channel = channels[id];
    channel.visible     = signal.enabled;
    channel.panel       = id % count;
    channel.color       = ImColor::HSV(std::fmod(id * 0.618034f, 1.0f), 0.65f, 0.95f);
    traces[id].label    = signal.name + (signal.unit.empty() ? "" : " (" + signal.unit + ")") + "##" + std::to_string(id);
  }
  SetTrigger(settings);
  ResetLimits();
}
#ifdef FD_RTPLOT_HDF
Scope::Scope(Recording& recorder, std::size_t count, Settings settings) : Scope(recorder.Source(), count, settings) {
  recording = &recorder;
  for (const auto& signal : plot.Signals()) selected.push_back(signal.enabled);
}
bool Scope::ExportCapture(const std::string& path, const std::vector<bool>& enabled, std::size_t panel) {
  if (!recording) return false;
  lastExport.clear();
  const std::filesystem::path requested(path);
  auto                        candidate = requested;
  std::error_code             ec;
  for (size_t suffix = 1; std::filesystem::is_regular_file(candidate, ec); ++suffix) {
    candidate = requested.parent_path() / (requested.stem().string() + "-" + std::to_string(suffix) + requested.extension().string());
  }
  if (!recording->Export(candidate.string(), enabled, frame, GetTime(panel))) return false;
  lastExport = candidate.string();
  return true;
}
void Scope::RecordingControls() {
  recording->Poll();
  const bool active = recording->Active();
  if (active) {
    ImGui::Text("Recording %.1f s", recording->Duration());
    ImGui::SameLine();
    if (ImGui::Button("Stop recording")) recording->Stop();
  }
  if (recording->Dropped()) ImGui::Text("Dropped rows: %llu", static_cast<unsigned long long>(recording->Dropped()));
  if (!recording->Error().empty()) ImGui::TextWrapped("%s", recording->Error().c_str());
  if (!lastExport.empty()) ImGui::TextWrapped("Exported %s", lastExport.c_str());
  if (!ImGui::CollapsingHeader("Recording")) return;
  if (!active) ImGui::Text("Stopped %.1f s", recording->Duration());
  ImGui::SetNextItemWidth(260);
  ImGui::InputText("##destination", destination, sizeof(destination));
  ImGui::SameLine();
  const auto key    = "Recording path##" + std::to_string(ImGui::GetID("path"));
  auto*      dialog = ImGuiFileDialog::Instance();
  if (ImGui::Button("Browse")) {
    IGFD::FileDialogConfig config;
    config.path     = ".";
    config.fileName = "signals.h5";
    config.flags    = ImGuiFileDialogFlags_Modal;
    dialog->OpenDialog(key, "Select a new HDF5 file", ".h5", config);
  }
  if (dialog->Display(key)) {
    if (dialog->IsOk()) {
      const auto path = dialog->GetFilePathName();
      if (path.size() < sizeof(destination)) std::snprintf(destination, sizeof(destination), "%s", path.c_str());
      else destination[0] = 0;
    }
    dialog->Close();
  }
  if (!destination[0]) ImGui::TextUnformatted("Enter a destination path");
  const auto count = std::count(selected.begin(), selected.end(), true);
  const auto label = std::to_string(count) + " selected";
  ImGui::SetNextItemWidth(180);
  if (ImGui::BeginCombo(active ? "Export signals" : "Record signals", label.c_str())) {
    for (size_t id = 0; id < selected.size(); ++id) {
      const auto& signal = plot.Signals()[id];
      if (!signal.enabled) continue;
      ImGui::PushID(int(id));
      bool enabled = selected[id];
      if (ImGui::Checkbox(signal.name.c_str(), &enabled)) selected[id] = enabled;
      ImGui::PopID();
    }
    ImGui::EndCombo();
  }
  ImGui::BeginDisabled(!count || !destination[0]);
  if (!captureOnly && !active && ImGui::Button("Start recording")) recording->Start(destination, selected);
  if (!captureOnly && !active) ImGui::SameLine();
  ImGui::BeginDisabled(frame.traces.empty());
  if (ImGui::Button(frame.triggerUs ? "Export trigger" : "Export window")) ExportCapture(destination, selected, exportPanel);
  ImGui::EndDisabled();
  if (!frame.triggerUs && !linked && panels.size() > 1) {
    ImGui::SameLine();
    ImGui::SetNextItemWidth(110);
    ImGui::SliderInt("Panel", &exportPanel, 0, int(panels.size() - 1));
  }
  if (frame.decimation > 1) ImGui::Text("Capture retains 1 in %u samples", frame.decimation);
  ImGui::EndDisabled();
}
#endif
void Scope::SetTrigger(Settings settings) {
  plot.RequestConfigure(settings);
  draft = trigger = settings;
  invalid         = false;
}
void Scope::SetChannel(std::size_t id, Channel channel) {
  if (channel.panel >= panels.size() || channel.axis < 0 || channel.axis > 2 || (channel.visible && !plot.Signals().at(id).enabled))
    throw std::invalid_argument("invalid channel");
  auto& old = channels.at(id);
  if (channel.visible && (!old.visible || old.panel != channel.panel || old.axis != channel.axis)) panels[channel.panel].fit[channel.axis] = true;
  old = channel;
}
std::size_t Scope::TimePanel(std::size_t panel) const {
  if (panel >= panels.size()) throw std::out_of_range("invalid panel");
  return linked ? 0 : panel;
}
void Scope::SetLinked(bool enabled) {
  if (linked == enabled) return;
  if (!enabled) {
    for (auto& panel : panels) {
      panel.time   = panels.front().time;
      panel.follow = panels.front().follow;
    }
  }
  linked = enabled;
}
void Scope::SetTime(std::size_t panel, Range range) {
  if (!Valid(range)) throw std::invalid_argument("invalid time range");
  auto& view  = panels[TimePanel(panel)];
  view.time   = range;
  view.follow = false;
}
Range Scope::GetTime(std::size_t panel) const { return panels[TimePanel(panel)].time; }
bool  Scope::Following(std::size_t panel) const { return panels[TimePanel(panel)].follow; }
void  Scope::SetFollow(std::size_t panel, bool enabled) {
  auto& view  = panels[TimePanel(panel)];
  view.follow = enabled;
  if (enabled) SetWindow(panel, view.time.max - view.time.min);
}
void Scope::SetWindow(std::size_t panel, double widthUs) {
  auto&        view = panels[TimePanel(panel)];
  const double end  = view.follow ? double(frame.endUs) : view.time.max;
  const Range  range{end - widthUs, end};
  if (!Valid(range)) throw std::invalid_argument("invalid window");
  view.time = range;
}
void Scope::SetVertical(std::size_t panel, int axis, Range range) {
  if (!Valid(range)) throw std::invalid_argument("invalid vertical range");
  auto& view             = panels.at(panel);
  view.vertical.at(axis) = range;
  view.fit.at(axis)      = false;
}
Range Scope::GetVertical(std::size_t panel, int axis) const { return panels.at(panel).vertical.at(axis); }
void  Scope::Autoscale() {
  for (auto& panel : panels) panel.fit.fill(true);
}
void Scope::Clear() {
  frame = {};
  for (auto& trace : traces) trace.pixels = 0;
  ResetLimits();
  if (trigger.mode == Mode::Single) plot.RequestConfigure(trigger);
}
void Scope::ResetLimits() {
  const double width = std::max(1.0, double(trigger.preUs) + trigger.postUs);
  for (auto& panel : panels) {
    panel      = Panel{};
    panel.time = {double(frame.endUs) - width, double(frame.endUs)};
  }
}
void Scope::TriggerControls() {
  if (!ImGui::CollapsingHeader("Trigger")) return;
  int mode = int(draft.mode);
  if (ImGui::Combo("Mode", &mode, "Free\0Auto\0Normal\0Single\0")) draft.mode = Mode(mode);
  const auto& signals = plot.Signals();
  if (ImGui::BeginCombo("Source", signals[draft.source].name.c_str())) {
    for (std::size_t id = 0; id < signals.size(); ++id) {
      if (!signals[id].enabled) continue;
      ImGui::PushID(int(id));
      if (ImGui::Selectable(signals[id].name.c_str(), id == draft.source)) draft.source = id;
      ImGui::PopID();
    }
    ImGui::EndCombo();
  }
  int edge = int(draft.edge);
  if (ImGui::Combo("Edge", &edge, "Rising\0Falling\0")) draft.edge = Edge(edge);
  ImGui::InputDouble("Level", &draft.level);
  ImGui::InputDouble("Hysteresis", &draft.hysteresis);
  ImGui::InputScalar("Decimation (1:N)", ImGuiDataType_U32, &draft.decimation);
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Store one sample in N. Trigger detection uses every sample.");
  ImGui::InputScalar("Pre-trigger (us)", ImGuiDataType_S64, &draft.preUs);
  ImGui::InputScalar("Post-trigger (us)", ImGuiDataType_S64, &draft.postUs);
  ImGui::InputScalar("Holdoff (us)", ImGuiDataType_S64, &draft.holdoffUs);
  auto timeout    = draft.timeout.count();
  auto completion = draft.completionTimeout.count();
  if (ImGui::InputScalar("Auto timeout (ms)", ImGuiDataType_S64, &timeout)) draft.timeout = std::chrono::milliseconds(timeout);
  if (ImGui::InputScalar("Completion timeout (ms)", ImGuiDataType_S64, &completion)) draft.completionTimeout = std::chrono::milliseconds(completion);
  if (ImGui::Button("Apply / rearm")) {
    try {
      SetTrigger(draft);
      ResetLimits();
    } catch (const std::invalid_argument&) { invalid = true; }
  }
  if (invalid) ImGui::TextUnformatted("Check trigger settings and use a decimation of at least 1.");
}
void Scope::Controls() {
#ifdef FD_RTPLOT_HDF
  if (recording) RecordingControls();
#endif
  if (ImGui::Button(running ? "Pause" : "Run")) SetRunning(!running);
  ImGui::SameLine();
  if (ImGui::Button("Live")) {
    SetRunning(true);
    for (std::size_t i = 0; i < panels.size(); ++i) SetFollow(i, true);
  }
  ImGui::SameLine();
  if (ImGui::Button("Autoscale")) Autoscale();
  ImGui::SameLine();
  if (ImGui::Button("Reset limits")) ResetLimits();
  if (linked || panels.size() == 1) {
    ImGui::SameLine();
    ImGui::Text("Start %.6f s", GetTime(0).min / 1e6);
  }
  if (panels.size() > 1) {
    bool link = linked;
    if (ImGui::Checkbox("Link time axes", &link)) SetLinked(link);
    ImGui::SameLine();
    int arrangement = int(layout);
    ImGui::SetNextItemWidth(140);
    if (ImGui::Combo("Layout", &arrangement, "Stacked\0Side by side\0")) SetLayout(Layout(arrangement));
  }
  if (frame.timedOut) ImGui::TextUnformatted("Capture timed out");
  for (auto id : frame.incomplete) ImGui::Text("Incomplete: %s", plot.Signals()[id].name.c_str());
  if (ImGui::CollapsingHeader("Time range")) {
    for (std::size_t i = 0; i < (linked ? 1 : panels.size()); ++i) {
      ImGui::PushID(int(i));
      if (!linked) ImGui::Text("Plot %zu", i + 1);
      bool follow = Following(i);
      if (ImGui::Checkbox("Follow", &follow)) SetFollow(i, follow);
      auto   range = GetTime(i);
      double width = range.max - range.min;
      if (ImGui::InputDouble("Window (us)", &width, 0, 0, "%.6g", ImGuiInputTextFlags_EnterReturnsTrue) && Valid({range.max - width, range.max}))
        SetWindow(i, width);
      double limits[] = {range.min, range.max};
      if (ImGui::InputScalarN("Limits (us)", ImGuiDataType_Double, limits, 2, nullptr, nullptr, "%.6f", ImGuiInputTextFlags_EnterReturnsTrue) &&
          Valid({limits[0], limits[1]}))
        SetTime(i, {limits[0], limits[1]});
      ImGui::PopID();
    }
  }
  if (ImGui::CollapsingHeader("Signals")) {
    for (std::size_t id = 0; id < channels.size(); ++id) {
      if (!plot.Signals()[id].enabled) continue;
      ImGui::PushID(int(id));
      auto channel = channels[id];
      ImGui::Checkbox(traces[id].label.c_str(), &channel.visible);
      ImGui::SameLine();
      ImGui::ColorEdit3("##color", &channel.color.x, ImGuiColorEditFlags_NoInputs);
      ImGui::SameLine();
      int panel = int(channel.panel) + 1;
      ImGui::SetNextItemWidth(90);
      if (ImGui::InputInt("Plot", &panel)) channel.panel = std::clamp(panel, 1, int(panels.size())) - 1;
      ImGui::SameLine();
      ImGui::SetNextItemWidth(70);
      ImGui::Combo("Axis", &channel.axis, "Y1\0Y2\0Y3\0");
      SetChannel(id, channel);
      ImGui::PopID();
    }
  }
  TriggerControls();
}
void Scope::DrawPanel(std::size_t panel, ImVec2 size) {
  auto&               view   = panels[panel];
  auto&               time   = panels[TimePanel(panel)];
  const auto          before = time.time;
  std::array<bool, 3> used{};
  for (const auto& channel : channels) {
    if (channel.visible && channel.panel == panel) used[channel.axis] = true;
  }
  for (int axis = 0; axis < 3; ++axis) {
    if (used[axis] && view.fit[axis] && !frame.traces.empty()) ImPlot::SetNextAxisToFit(ImAxis_Y1 + axis);
  }
  // Keep ImPlot coordinates relative to the visible left edge, including during navigation.
  const double widthUs = before.max - before.min;
  const double unitUs  = widthUs >= 1e6 ? 1e6 : widthUs >= 1000 ? 1000 : 1;
  const char*  label   = unitUs == 1e6 ? "Elapsed (s)" : unitUs == 1000 ? "Elapsed (ms)" : "Elapsed (us)";
  const double width   = widthUs / unitUs;
  Range        elapsed{0, width};
  char         title[80] = "###scope";
  if (!linked && panels.size() > 1) std::snprintf(title, sizeof(title), "Start %.6f s###scope", before.min / 1e6);
  if (!ImPlot::BeginPlot(title, size)) return;
  ImPlot::SetupAxis(ImAxis_X1, label);
  ImPlot::SetupAxisFormat(ImAxis_X1, FormatElapsed);
  ImPlot::SetupAxisLinks(ImAxis_X1, &elapsed.min, &elapsed.max);
  ImPlot::SetupLegend(ImPlotLocation_NorthWest, ImPlotLegendFlags_NoButtons);
  for (int axis = 0; axis < 3; ++axis) {
    if (!used[axis] && axis != 0) continue;
    const auto flags = axis ? ImPlotAxisFlags_AuxDefault : ImPlotAxisFlags_None;
    ImPlot::SetupAxis(ImAxis_Y1 + axis, nullptr, flags | ImPlotAxisFlags_RangeFit);
    auto& range = view.vertical[axis];
    ImPlot::SetupAxisLinks(ImAxis_Y1 + axis, &range.min, &range.max);
  }
  const auto  limits = ImPlot::GetPlotLimits().X;
  const Range window{before.min + limits.Min * unitUs, before.min + limits.Max * unitUs};
  const auto  pixels = std::size_t(std::max(1.0f, ImPlot::GetPlotSize().x));
  for (std::size_t id = 0; id < channels.size(); ++id) {
    const auto& channel = channels[id];
    if (!channel.visible || channel.panel != panel || frame.traces.empty()) continue;
    auto& trace = traces[id];
    if (trace.pixels != pixels || Changed(trace.window, window)) {
      Reduce(frame.traces[id], window, pixels, trace.points);
      trace.window = window;
      trace.pixels = pixels;
    }
    ImPlot::SetAxis(ImAxis_Y1 + channel.axis);
    ImPlotSpec spec;
    spec.LineColor  = channel.color;
    spec.LineWeight = 1.5f;
    if (trace.points.size() <= pixels / 4) {
      spec.Marker     = ImPlotMarker_Circle;
      spec.MarkerSize = 2;
    }
    DisplayTrace display{trace.points.data(), before.min, unitUs};
    ImPlot::PlotLineG(trace.label.c_str(), GetPoint, &display, int(trace.points.size()), spec);
    if (!trace.points.empty()) view.fit[channel.axis] = false;
  }
  if (frame.triggerUs) {
    const double crossing = (*frame.triggerUs - before.min) / unitUs;
    ImPlot::PlotInfLines("##trigger", &crossing, 1, {ImPlotProp_Flags, ImPlotItemFlags_NoFit | ImPlotItemFlags_NoLegend});
  }
  ImPlot::EndPlot();
  if (Changed(elapsed, {0, width})) {
    time.time   = {before.min + elapsed.min * unitUs, before.min + elapsed.max * unitUs};
    time.follow = false;
  }
}
void Scope::Draw(ImVec2 size) {
  ImGui::PushID(this);
  if (running && plot.TryTake(frame)) {
    for (auto& trace : traces) trace.pixels = 0;
    for (std::size_t i = 0; i < panels.size(); ++i) {
      if (Following(i)) SetFollow(i, true);
    }
  }
  Controls();
  const auto available = ImGui::GetContentRegionAvail();
  if (size.x <= 0) size.x = available.x;
  if (size.y <= 0) size.y = available.y;
  const auto spacing = ImGui::GetStyle().ItemSpacing;
  const auto count   = float(panels.size());
  if (layout == Layout::Stacked) size.y = (size.y - spacing.y * (count - 1)) / count;
  else size.x = (size.x - spacing.x * (count - 1)) / count;
  size.x = std::max(160.0f, size.x);
  size.y = std::max(120.0f, size.y);
  for (std::size_t i = 0; i < panels.size(); ++i) {
    if (i && layout == Layout::SideBySide) ImGui::SameLine();
    ImGui::PushID(int(i));
    DrawPanel(i, size);
    ImGui::PopID();
  }
  ImGui::PopID();
}
} // namespace RtPlot

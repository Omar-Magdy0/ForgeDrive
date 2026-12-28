#include "RtPlotImGui.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <implot.h>
#ifdef FD_RTPLOT_HDF
#include <ImGuiFileDialog.h>
#include <filesystem>
#endif
#include <limits>
#include <stdexcept>
#include <utility>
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
Scope::Scope(Plot& plot, std::size_t count, Settings settings) : plot(plot), channels(plot.Signals().size()), traces(channels.size()) {
  if (!count || count > 128) throw std::invalid_argument("invalid plot count");
  const auto column = AddColumn();
  for (std::size_t i = 0; i < count; ++i) AddPlot(column);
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
bool Scope::ExportCapture(const std::string& path, const std::vector<bool>& enabled, std::optional<PlotId> panel) {
  if (!recording) return false;
  lastExport.clear();
  const auto                  id = panel.value_or(FirstPanel().id);
  const std::filesystem::path requested(path);
  auto                        candidate = requested;
  std::error_code             ec;
  for (size_t suffix = 1; std::filesystem::is_regular_file(candidate, ec); ++suffix) {
    candidate = requested.parent_path() / (requested.stem().string() + "-" + std::to_string(suffix) + requested.extension().string());
  }
  if (!recording->Export(candidate.string(), enabled, frame, VisibleRange(id))) return false;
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
  const auto key    = "Recording path##" + std::to_string(ImGui::GetID("path"));
  auto*      dialog = ImGuiFileDialog::Instance();
  if (ImGui::BeginPopup("Recording")) {
    if (!active) ImGui::Text("Stopped %.1f s", recording->Duration());
    ImGui::SetNextItemWidth(260);
    ImGui::InputText("##destination", destination, sizeof(destination));
    ImGui::SameLine();
    if (ImGui::Button("Browse")) {
      IGFD::FileDialogConfig config;
      config.path     = ".";
      config.fileName = "signals.h5";
      config.flags    = ImGuiFileDialogFlags_Modal;
      dialog->OpenDialog(key, "Select a new HDF5 file", ".h5", config);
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
    if (!frame.triggerUs && !linked && PlotCount() > 1) {
      ImGui::SameLine();
      ImGui::SetNextItemWidth(110);
      if (ImGui::BeginCombo("Plot", FindPanel(exportPanel).title.c_str())) {
        for (const auto& column : columns) {
          for (const auto& panel : column.panels) {
            ImGui::PushID(int(panel.id));
            if (ImGui::Selectable(panel.title.c_str(), exportPanel == panel.id)) exportPanel = panel.id;
            ImGui::PopID();
          }
        }
        ImGui::EndCombo();
      }
    }
    if (frame.decimation > 1) ImGui::Text("Capture retains 1 in %u samples", frame.decimation);
    ImGui::EndDisabled();
    ImGui::EndPopup();
  }
  if (dialog->Display(key)) {
    if (dialog->IsOk()) {
      const auto path = dialog->GetFilePathName();
      if (path.size() < sizeof(destination)) std::snprintf(destination, sizeof(destination), "%s", path.c_str());
      else destination[0] = 0;
    }
    dialog->Close();
  }
}
#endif
void Scope::SetTrigger(Settings settings) {
  plot.RequestConfigure(settings);
  if (settings.mode != Mode::Free && (settings.preUs != trigger.preUs || settings.postUs != trigger.postUs)) {
    const double width = std::max(1.0, double(settings.preUs) + settings.postUs);
    for (auto& column : columns)
      for (auto& panel : column.panels) panel.durationUs = width;
  }
  draft = trigger = settings;
  missingSource.clear();
  invalid = false;
}
Scope::Column& Scope::FindColumn(ColumnId id) {
  for (auto& column : columns)
    if (column.id == id) return column;
  throw std::out_of_range("invalid column");
}
const Scope::Panel& Scope::FindPanel(PlotId id) const {
  for (const auto& column : columns)
    for (const auto& panel : column.panels)
      if (panel.id == id) return panel;
  throw std::out_of_range("invalid plot");
}
Scope::Panel&       Scope::FindPanel(PlotId id) { return const_cast<Panel&>(std::as_const(*this).FindPanel(id)); }
const Scope::Panel& Scope::FirstPanel() const {
  for (const auto& column : columns)
    if (!column.panels.empty()) return column.panels.front();
  throw std::logic_error("empty layout");
}
std::size_t Scope::PlotCount() const {
  std::size_t count = 0;
  for (const auto& column : columns) count += column.panels.size();
  return count;
}
ColumnId Scope::AddColumn() {
  if (columns.size() >= 64 || nextColumn == std::numeric_limits<ColumnId>::max()) throw std::length_error("too many columns");
  columns.push_back({nextColumn});
  return nextColumn++;
}
PlotId Scope::AddPlot(ColumnId column) {
  auto&      target = FindColumn(column);
  const auto count  = PlotCount();
  if (count >= 128 || nextPanel == std::numeric_limits<PlotId>::max()) throw std::length_error("too many plots");
  Panel panel{nextPanel, "Plot " + std::to_string(nextPanel + 1)};
  if (count) {
    panel.durationUs = FirstPanel().durationUs;
    panel.frozen     = FirstPanel().frozen;
  }
  target.panels.push_back(std::move(panel));
  return nextPanel++;
}
bool Scope::RemoveColumn(ColumnId id) {
  auto& source = FindColumn(id);
  if (columns.size() == 1) return false;
  const auto index  = std::size_t(&source - columns.data());
  auto&      target = columns[index ? index - 1 : 1].panels;
  target.insert(target.end(), std::make_move_iterator(source.panels.begin()), std::make_move_iterator(source.panels.end()));
  columns.erase(columns.begin() + index);
  return true;
}
bool Scope::RemovePlot(PlotId id) {
  FindPanel(id);
  if (PlotCount() == 1) return false;
  for (auto& column : columns) {
    auto& list = column.panels;
    auto  it   = std::find_if(list.begin(), list.end(), [id](const Panel& panel) { return panel.id == id; });
    if (it != list.end()) {
      list.erase(it);
      break;
    }
  }
  const auto replacement = FirstPanel().id;
  for (auto& channel : channels)
    if (channel.panel == id) channel.panel = replacement;
  for (auto& entry : unresolved)
    if (entry.channel.panel == id) entry.channel.panel = replacement;
#ifdef FD_RTPLOT_HDF
  if (exportPanel == id) exportPanel = replacement;
#endif
  return true;
}
void Scope::MovePlot(PlotId id, ColumnId column, std::size_t position) {
  auto& target = FindColumn(column).panels;
  for (auto& item : columns) {
    auto& source = item.panels;
    auto  it     = std::find_if(source.begin(), source.end(), [id](const Panel& panel) { return panel.id == id; });
    if (it == source.end()) continue;
    if (&source != &target) target.reserve(target.size() + 1);
    Panel panel = std::move(*it);
    source.erase(it);
    target.insert(target.begin() + std::min(position, target.size()), std::move(panel));
    return;
  }
  throw std::out_of_range("invalid plot");
}
void Scope::SetTitle(PlotId id, std::string title) {
  if (title.size() > 128 || title.find("##") != std::string::npos || title.find('\0') != std::string::npos) throw std::invalid_argument("invalid title");
  FindPanel(id).title = std::move(title);
}
void Scope::SetChannel(std::size_t id, Channel channel) {
  auto& panel = FindPanel(channel.panel);
  if (channel.axis < 0 || channel.axis > 2 || (channel.visible && !plot.Signals().at(id).enabled)) throw std::invalid_argument("invalid channel");
  auto& old = channels.at(id);
  if (channel.visible && (!old.visible || old.panel != channel.panel || old.axis != channel.axis)) panel.fit[channel.axis] = true;
  old = channel;
}
void Scope::SetRunning(bool enabled) {
  if (running == enabled) return;
  if (!enabled && !frame.triggerUs) {
    for (auto& column : columns)
      for (auto& panel : column.panels) panel.frozen = VisibleRange(panel.id);
  }
  running = enabled;
}
void Scope::SetLinked(bool enabled) {
  if (linked == enabled) return;
  linked = enabled;
  if (!linked) return;
  const auto duration = FirstPanel().durationUs;
  const auto frozen   = FirstPanel().frozen;
  for (auto& column : columns) {
    for (auto& panel : column.panels) {
      panel.durationUs = duration;
      panel.frozen     = frozen;
    }
  }
}
Range Scope::VisibleRange(PlotId id) const {
  const auto& panel = FindPanel(id);
  if (!running || frame.triggerUs) return panel.frozen;
  const double end = frame.endUs;
  return {end - panel.durationUs, end};
}
Range Scope::FitSpan(const Frame& frame, double width, double center) {
  const double end   = frame.endUs;
  const double begin = std::min(double(frame.beginUs), end - 1);
  width              = std::clamp(width, 1.0, end - begin);
  const double left  = std::clamp(center - width / 2, begin, end - width);
  return {left, left + width};
}
void Scope::SetSpan(PlotId id, double durationUs) {
  if (!std::isfinite(durationUs) || durationUs < 1 || durationUs > double(std::numeric_limits<Time>::max())) throw std::invalid_argument("invalid span");
  auto& panel = FindPanel(id);
  if (running && !frame.triggerUs) {
    SetViewport(panel, {double(frame.endUs) - durationUs, double(frame.endUs)});
    return;
  }
  const auto   current = VisibleRange(id);
  const double center  = frame.triggerUs ? double(*frame.triggerUs) : current.min + (current.max - current.min) / 2;
  SetViewport(panel, FitSpan(frame, durationUs, center));
}
void Scope::SetViewport(Panel& panel, Range range) {
  if (!Valid(range)) return;
  const auto update = [&](Panel& target) {
    if (running || frame.triggerUs) target.durationUs = range.max - range.min;
    if (!running || frame.triggerUs) target.frozen = range;
  };
  if (linked) {
    for (auto& column : columns)
      for (auto& target : column.panels) update(target);
  } else update(panel);
}
void Scope::SetVertical(PlotId panel, int axis, Range range) {
  if (!Valid(range)) throw std::invalid_argument("invalid vertical range");
  auto& view             = FindPanel(panel);
  view.vertical.at(axis) = range;
  view.fit.at(axis)      = false;
}
Range Scope::GetVertical(PlotId panel, int axis) const { return FindPanel(panel).vertical.at(axis); }
void  Scope::Autoscale() {
  for (auto& column : columns)
    for (auto& panel : column.panels) panel.fit.fill(true);
}
void Scope::Clear() {
  frame = {};
  for (auto& trace : traces) trace.pixels = 0;
  for (auto& column : columns)
    for (auto& panel : column.panels) panel.frozen = {-panel.durationUs, 0};
  if (trigger.mode == Mode::Single) plot.RequestConfigure(trigger);
}
void Scope::ResetLimits() {
  const double width = std::max(1.0, double(trigger.preUs) + trigger.postUs);
  for (auto& column : columns) {
    for (auto& panel : column.panels) {
      panel.durationUs = width;
      panel.frozen     = {double(frame.beginUs), double(frame.endUs)};
      if (!Valid(panel.frozen)) panel.frozen = {double(frame.endUs) - width, double(frame.endUs)};
    }
  }
  Autoscale();
}
void Scope::TriggerControls() {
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
    } catch (const std::invalid_argument&) { invalid = true; }
  }
  if (invalid) ImGui::TextUnformatted("Check trigger settings and use a decimation of at least 1.");
}
void Scope::LayoutControls() {
  ImGui::SetNextItemWidth(220);
  ImGui::InputText("##layoutPath", layoutPath, sizeof(layoutPath));
  ImGui::SameLine();
  if (ImGui::Button("Save Layout")) SaveLayout(layoutPath);
  ImGui::SameLine();
  if (ImGui::Button("Load Layout")) LoadLayout(layoutPath);
  if (!layoutError.empty()) ImGui::TextWrapped("%s", layoutError.c_str());
  if (!missingSource.empty()) ImGui::Text("Unavailable trigger: %s", missingSource.c_str());
  for (const auto& entry : unresolved) ImGui::Text("Unavailable signal: %s", entry.key.c_str());
  if (columns.size() < 64 && ImGui::Button("Add column")) AddColumn();
  const auto count = PlotCount();
  for (std::size_t c = 0; c < columns.size(); ++c) {
    auto& column = columns[c];
    ImGui::PushID(int(column.id));
    ImGui::Text("Column %zu", c + 1);
    ImGui::SameLine();
    ImGui::SetNextItemWidth(90);
    ImGui::DragFloat("Width", &column.width, 0.01f, 0.1f, 10, "%.2f", ImGuiSliderFlags_AlwaysClamp);
    ImGui::SameLine();
    if (count < 128 && ImGui::Button("Add plot")) AddPlot(column.id);
    if (columns.size() > 1) {
      ImGui::SameLine();
      if (ImGui::Button("Remove column")) {
        RemoveColumn(column.id);
        ImGui::PopID();
        return;
      }
    }
    for (std::size_t i = 0; i < column.panels.size(); ++i) {
      auto& panel = column.panels[i];
      ImGui::PushID(int(panel.id));
      char title[129];
      std::snprintf(title, sizeof(title), "%s", panel.title.c_str());
      ImGui::SetNextItemWidth(160);
      if (ImGui::InputText("##title", title, sizeof(title)) && !std::strstr(title, "##")) panel.title = title;
      ImGui::SameLine();
      ImGui::SetNextItemWidth(80);
      ImGui::DragFloat("Height", &panel.height, 0.01f, 0.1f, 10, "%.2f", ImGuiSliderFlags_AlwaysClamp);
      ImGui::SameLine();
      if (i && ImGui::SmallButton("Up")) {
        std::swap(column.panels[i], column.panels[i - 1]);
        ImGui::PopID();
        ImGui::PopID();
        return;
      }
      ImGui::SameLine();
      if (i + 1 < column.panels.size() && ImGui::SmallButton("Down")) {
        std::swap(column.panels[i], column.panels[i + 1]);
        ImGui::PopID();
        ImGui::PopID();
        return;
      }
      ImGui::SameLine();
      if (c && ImGui::SmallButton("Left")) {
        MovePlot(panel.id, columns[c - 1].id, columns[c - 1].panels.size());
        ImGui::PopID();
        ImGui::PopID();
        return;
      }
      ImGui::SameLine();
      if (c + 1 < columns.size() && ImGui::SmallButton("Right")) {
        MovePlot(panel.id, columns[c + 1].id, columns[c + 1].panels.size());
        ImGui::PopID();
        ImGui::PopID();
        return;
      }
      ImGui::SameLine();
      if (count > 1 && ImGui::SmallButton("Remove")) {
        RemovePlot(panel.id);
        ImGui::PopID();
        ImGui::PopID();
        return;
      }
      ImGui::PopID();
    }
    ImGui::PopID();
  }
}
void Scope::Controls() {
#ifdef FD_RTPLOT_HDF
  if (recording) RecordingControls();
#endif
  if (ImGui::Button(running ? "Pause" : "Run")) SetRunning(!running);
  ImGui::SameLine();
  if (ImGui::Button("Autoscale")) Autoscale();
  ImGui::SameLine();
  if (ImGui::Button("Reset limits")) ResetLimits();
  if (frame.originUs) {
    ImGui::SameLine();
    ImGui::Text("Start %.6f s", *frame.originUs / 1e6);
  }
  if (frame.triggerUs) {
    ImGui::SameLine();
    ImGui::Text("Trigger %.6f s", *frame.triggerUs / 1e6);
  }
  bool link = linked;
  if (ImGui::Checkbox("Link time axes", &link)) SetLinked(link);
  const auto spanControl = [&](const Panel& panel) {
    ImGui::PushID(int(panel.id));
    const auto range  = VisibleRange(panel.id);
    double     spanMs = (range.max - range.min) / 1000;
    ImGui::SetNextItemWidth(105);
    if (ImGui::InputDouble("Span (ms)", &spanMs, 0, 0, "%.3f", ImGuiInputTextFlags_EnterReturnsTrue) && spanMs >= 0.001 &&
        spanMs <= double(std::numeric_limits<Time>::max()) / 1000)
      SetSpan(panel.id, spanMs * 1000);
    ImGui::SameLine();
    if (ImGui::SmallButton("+##zoomX")) SetSpan(panel.id, std::max(1.0, (range.max - range.min) / 2));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Zoom in horizontally");
    ImGui::SameLine();
    if (ImGui::SmallButton("-##zoomX")) SetSpan(panel.id, std::min(double(std::numeric_limits<Time>::max()), (range.max - range.min) * 2));
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Zoom out horizontally");
    ImGui::PopID();
  };
  if (linked || PlotCount() == 1) {
    ImGui::SameLine();
    spanControl(FirstPanel());
  } else {
    for (const auto& column : columns) {
      for (const auto& panel : column.panels) {
        ImGui::TextUnformatted(panel.title.c_str());
        ImGui::SameLine();
        spanControl(panel);
      }
    }
  }
  const auto menu = [](const char* name) {
    if (ImGui::GetCursorScreenPos().x + ImGui::GetContentRegionAvail().x - ImGui::GetItemRectMax().x >=
        ImGui::CalcTextSize(name).x + 2 * ImGui::GetStyle().FramePadding.x + ImGui::GetStyle().ItemSpacing.x)
      ImGui::SameLine();
    if (ImGui::Button(name)) ImGui::OpenPopup(name);
  };
  menu("Layout");
  menu("Signals");
  menu("Trigger");
#ifdef FD_RTPLOT_HDF
  if (recording) menu("Recording");
#endif
  if (ImGui::BeginPopup("Layout")) {
    LayoutControls();
    ImGui::EndPopup();
  }
  if (ImGui::BeginPopup("Trigger")) {
    TriggerControls();
    ImGui::EndPopup();
  }
  if (frame.timedOut) ImGui::TextUnformatted("Capture timed out");
  for (auto id : frame.incomplete) ImGui::Text("Incomplete: %s", plot.Signals()[id].name.c_str());
  if (ImGui::BeginPopup("Signals")) {
    for (std::size_t id = 0; id < channels.size(); ++id) {
      if (!plot.Signals()[id].enabled) continue;
      ImGui::PushID(int(id));
      auto channel = channels[id];
      ImGui::Checkbox(traces[id].label.c_str(), &channel.visible);
      ImGui::SameLine();
      ImGui::ColorEdit3("##color", &channel.color.x, ImGuiColorEditFlags_NoInputs);
      ImGui::SameLine();
      ImGui::SetNextItemWidth(130);
      if (ImGui::BeginCombo("Plot", FindPanel(channel.panel).title.c_str())) {
        for (const auto& column : columns) {
          for (const auto& panel : column.panels) {
            ImGui::PushID(int(panel.id));
            if (ImGui::Selectable(panel.title.c_str(), channel.panel == panel.id)) channel.panel = panel.id;
            ImGui::PopID();
          }
        }
        ImGui::EndCombo();
      }
      ImGui::SameLine();
      ImGui::SetNextItemWidth(70);
      ImGui::Combo("Axis", &channel.axis, "Y1\0Y2\0Y3\0");
      SetChannel(id, channel);
      ImGui::PopID();
    }
    ImGui::EndPopup();
  }
}
void Scope::DrawPanel(Panel& view, ImVec2 size, bool showTimeAxis) {
  const auto          panel  = view.id;
  const auto          before = VisibleRange(panel);
  const bool          live   = running && !frame.triggerUs;
  std::array<bool, 3> used{};
  for (const auto& channel : channels) {
    if (channel.visible && channel.panel == panel) used[channel.axis] = true;
  }
  for (int axis = 0; axis < 3; ++axis) {
    if (used[axis] && view.fit[axis] && !frame.traces.empty()) ImPlot::SetNextAxisToFit(ImAxis_Y1 + axis);
  }
  const double widthUs = before.max - before.min;
  const double unitUs  = widthUs >= 1e6 ? 1e6 : widthUs >= 1000 ? 1000 : 1;
  const char*  label   = unitUs == 1e6 ? "Elapsed (s)" : unitUs == 1000 ? "Elapsed (ms)" : "Elapsed (us)";
  // A capture keeps its trigger at zero even when the user pans or zooms.
  // A rolling frame uses the live window's left edge, which stays fixed while paused.
  const double origin = frame.triggerUs ? double(*frame.triggerUs) : double(frame.endUs) - view.durationUs;
  const Range  initial{(before.min - origin) / unitUs, (before.max - origin) / unitUs};
  Range        elapsed = initial;
  char         title[150];
  std::snprintf(title, sizeof(title), "%s###scope", view.title.c_str());
  if (!ImPlot::BeginPlot(title, size)) return;
  if (frame.triggerUs) label = unitUs == 1e6 ? "From trigger (s)" : unitUs == 1000 ? "From trigger (ms)" : "From trigger (us)";
  ImPlotAxisFlags flags = ImPlotAxisFlags_None;
  if (live) flags |= ImPlotAxisFlags_NoMenus;
  if (!showTimeAxis) flags |= ImPlotAxisFlags_NoLabel | ImPlotAxisFlags_NoTickLabels | ImPlotAxisFlags_NoTickMarks;
  ImPlot::SetupAxis(ImAxis_X1, showTimeAxis ? label : nullptr, flags);
  ImPlot::SetupAxisFormat(ImAxis_X1, FormatElapsed);
  ImPlot::SetupAxisLinks(ImAxis_X1, &elapsed.min, &elapsed.max);
  if (frame.beginUs < frame.endUs && (!live || frame.beginUs <= before.min)) {
    ImPlot::SetupAxisLimitsConstraints(ImAxis_X1, (frame.beginUs - origin) / unitUs, (frame.endUs - origin) / unitUs);
  }
  ImPlot::SetupAxisZoomConstraints(ImAxis_X1, 1 / unitUs, std::numeric_limits<double>::max());
  ImPlot::SetupLegend(ImPlotLocation_NorthWest, ImPlotLegendFlags_NoButtons);
  for (int axis = 0; axis < 3; ++axis) {
    if (!used[axis] && axis != 0) continue;
    const auto flags = axis ? ImPlotAxisFlags_AuxDefault : ImPlotAxisFlags_None;
    ImPlot::SetupAxis(ImAxis_Y1 + axis, nullptr, flags | ImPlotAxisFlags_RangeFit);
    auto& range = view.vertical[axis];
    ImPlot::SetupAxisLinks(ImAxis_Y1 + axis, &range.min, &range.max);
  }
  const auto  limits = ImPlot::GetPlotLimits().X;
  const Range window{origin + limits.Min * unitUs, origin + limits.Max * unitUs};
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
    DisplayTrace display{trace.points.data(), origin, unitUs};
    ImPlot::PlotLineG(trace.label.c_str(), GetPoint, &display, int(trace.points.size()), spec);
    if (!trace.points.empty()) view.fit[channel.axis] = false;
  }
  if (frame.triggerUs) {
    const double crossing = 0;
    ImPlot::PlotInfLines("##trigger", &crossing, 1, {ImPlotProp_Flags, ImPlotItemFlags_NoFit | ImPlotItemFlags_NoLegend});
  }
  const bool pan = live && ImGui::IsMouseDragging(ImPlot::GetInputMap().Pan) && ImGui::GetIO().MouseDelta.x != 0 &&
                   (ImPlot::IsPlotHovered() || ImPlot::IsAxisHovered(ImAxis_X1));
  ImPlot::EndPlot();
  if (pan) SetRunning(false);
  if (Changed(elapsed, initial)) SetViewport(view, {origin + elapsed.min * unitUs, origin + elapsed.max * unitUs});
}
void Scope::Draw(ImVec2 size) {
  ImGui::PushID(this);
  const auto previousTrigger = frame.triggerUs;
  if (running && plot.TryTake(frame)) {
    for (auto& trace : traces) trace.pixels = 0;
    if (frame.triggerUs) {
      for (auto& column : columns) {
        for (auto& panel : column.panels) {
          const double offset = previousTrigger ? (panel.frozen.min + panel.frozen.max) / 2 - *previousTrigger : 0;
          panel.frozen        = FitSpan(frame, panel.durationUs, *frame.triggerUs + offset);
        }
      }
    }
  }
  Controls();
  const auto available = ImGui::GetContentRegionAvail();
  if (size.x <= 0) size.x = available.x;
  if (size.y <= 0) size.y = available.y;
  const auto spacing    = ImGui::GetStyle().ItemSpacing;
  float      totalWidth = 0;
  for (const auto& column : columns) totalWidth += column.width;
  const float width = size.x - spacing.x * (columns.size() - 1);
  for (auto& column : columns) {
    if (&column != &columns.front()) ImGui::SameLine();
    ImGui::PushID(int(column.id));
    const float columnWidth = std::max(160.0f, width * column.width / totalWidth);
    ImGui::BeginChild("##column", {columnWidth, std::max(120.0f, size.y)});
    const bool aligned     = linked && column.panels.size() > 1 && ImPlot::BeginAlignedPlots("##stack");
    float      totalHeight = 0;
    for (const auto& panel : column.panels) totalHeight += panel.height;
    const float height = size.y - spacing.y * (float(column.panels.size()) - 1);
    for (auto& panel : column.panels) {
      ImGui::PushID(int(panel.id));
      const bool showAxis = !linked || &panel == &column.panels.back();
      DrawPanel(panel, {columnWidth, std::max(120.0f, height * panel.height / totalHeight)}, showAxis);
      ImGui::PopID();
    }
    if (aligned) ImPlot::EndAlignedPlots();
    ImGui::EndChild();
    ImGui::PopID();
  }
  ImGui::PopID();
}
} // namespace RtPlot

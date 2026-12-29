#include "RtPlotImGui.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <implot.h>
#include <ImGuiFileDialog.h>
#include <filesystem>
#include <limits>
#include <stdexcept>
#include <type_traits>
#include <utility>
namespace RtPlot {
namespace {
bool Valid(Range range) { return range.min < range.max && std::isfinite(range.max - range.min); }
bool Changed(Range a, Range b) { return a.min != b.min || a.max != b.max; }
struct DisplayTrace {
  const Point* points;
  Time         originUs;
  double       unitUs;
};
ImPlotPoint GetPoint(int index, void* data) {
  const auto& trace = *static_cast<const DisplayTrace*>(data);
  const auto& point = trace.points[index];
  return {(point.timeUs - trace.originUs) / trace.unitUs, point.value};
}
double TimeUnit(double microseconds) {
  return microseconds >= 1e6 ? 1e6 : microseconds >= 1000 ? 1000 : 1;
}
template <typename T>
bool InputNumber(const char* label, T& value, const char* unit = "", double ticks = 1, bool enter = false) {
  const auto display = FormatNumber(double(value) / ticks, unit);
  auto input = display;
  const bool edited = ImGui::InputText(label, input.text, sizeof input.text, enter ? ImGuiInputTextFlags_EnterReturnsTrue : 0);
  if (ImGui::IsItemHovered()) {
    if constexpr (std::is_integral_v<T>) ImGui::SetTooltip("%lld %s", static_cast<long long>(value), ticks == 1000 ? "ms" : "us");
    else ImGui::SetTooltip("%.17g%s", value, *unit ? " us" : "");
  }
  if (!edited || std::strcmp(input.text, display.text) == 0) return false;
  const auto parsed = ParseNumber(input.text, unit, ticks);
  if (!parsed) return false;
  const auto converted = *parsed;
  if constexpr (std::is_integral_v<T>) {
    if (converted < 0 || converted >= std::ldexp(1.0L, std::numeric_limits<T>::digits) || std::abs(converted - std::round(converted)) > 1e-9L)
      return false;
    value = static_cast<T>(std::round(converted));
  } else {
    if (enter && (converted < 1 || converted > double(std::numeric_limits<Time>::max()))) return false;
    if (!std::isfinite(double(converted))) return false;
    value = double(converted);
  }
  return true;
}
int FormatTick(double value, char* buffer, int size, void*) {
  const int length = std::snprintf(buffer, size, "%.5g", value);
  return length < 0 || length >= size ? 0 : length;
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
  Frame snapshot;
  const bool current = running && plot.SnapshotTrigger(snapshot);
  if (!recording->Export(candidate.string(), enabled, current ? snapshot : frame, VisibleRange(id))) return false;
  lastExport = candidate.string();
  return true;
}
void Scope::RecordingControls() {
  recording->Poll();
  const bool active = recording->Active();
  if (active) {
    ImGui::Text("Recording %.5g s", recording->Duration());
    ImGui::SameLine();
    if (ImGui::Button("Stop recording")) recording->StopAsync();
  }
  if (recording->Finalizing()) ImGui::TextUnformatted("Finalizing recording");
  const auto stats = recording->Stats();
  if (stats.capacityRows) {
    ImGui::Text("Queue %.1f%%  Peak %.1f%%  Written %.0f rows/s  Pending %llu",
                100.0 * stats.queuedRows / stats.capacityRows, 100.0 * stats.peakRows / stats.capacityRows,
                stats.rowsPerSecond, static_cast<unsigned long long>(stats.pendingRows));
  }
  if (const auto dropped = recording->Dropped()) ImGui::Text("Dropped rows %s", FormatCount(dropped).c_str());
  if (!recording->Error().empty()) ImGui::TextWrapped("%s", recording->Error().c_str());
  if (!lastExport.empty()) ImGui::TextWrapped("Exported %s", lastExport.c_str());
  const auto key    = "Recording path##" + std::to_string(ImGui::GetID("path"));
  auto*      dialog = ImGuiFileDialog::Instance();
  if (ImGui::BeginPopup("Recording")) {
    if (!active) ImGui::Text("Stopped %.5g s", recording->Duration());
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
    const bool canStart = !captureOnly && !active && !recording->Finalizing();
    const size_t bytes = size_t(bufferMiB) * 1024 * 1024;
    if (canStart) {
      if (ImGui::Button("Start recording")) recording->Start(destination, selected, false, bytes);
      ImGui::SameLine();
    }
    ImGui::BeginDisabled(frame.traces.empty() && !running);
    if (ImGui::Button(frame.triggerUs || (running && trigger.mode != Mode::Free) ? "Export trigger" : "Export window")) ExportCapture(destination, selected, exportPanel);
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
    if (canStart) {
      ImGui::InputInt("Buffer MiB", &bufferMiB);
      bufferMiB = std::clamp(bufferMiB, 1, 1024);
      const size_t groups = plot.DeliveryMode() == Delivery::Shared ? 1 : count;
      const size_t width = 8 * count + 9 * groups;
      const size_t slots = size_t(bufferMiB) * 1024 * 1024 / std::max<size_t>(1, width);
      if (width && slots > 1) ImGui::Text("%zu rows/group  %.2f MiB allocated", slots - 1, (slots * width) / 1048576.0);
    }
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
    panel.panUs      = FirstPanel().panUs;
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
  running = enabled;
  if (running && !frame.triggerUs) {
    for (auto& column : columns)
      for (auto& panel : column.panels) panel.panUs = 0;
  }
}
void Scope::SetLinked(bool enabled) {
  linked = enabled;
  if (linked) {
    auto& first = FindPanel(FirstPanel().id);
    SetNavigation(first, first.durationUs, first.panUs);
  }
}
Range Scope::VisibleRange(PlotId id) const {
  const auto& panel = FindPanel(id);
  const double end = frame.endUs;
  const double width = panel.durationUs;
  if (running && !frame.triggerUs) return {end - width, end};

  const double available = double(frame.endUs - frame.beginUs);
  if (width >= available) {
    if (frame.triggerUs && available > 0) return {double(frame.beginUs), end};
    return {end - width, end};
  }
  const double left = frame.triggerUs ? double(*frame.triggerUs) - width / 2 : end - width;
  const double start = std::clamp(left + panel.panUs, double(frame.beginUs), end - width);
  return {start, start + width};
}
void Scope::SetSpan(PlotId id, double durationUs) {
  if (!std::isfinite(durationUs) || durationUs < 1 || durationUs > double(std::numeric_limits<Time>::max())) throw std::invalid_argument("invalid span");
  SetNavigation(FindPanel(id), durationUs, 0);
}
void Scope::SetNavigation(Panel& panel, double durationUs, double panUs) {
  if (linked) {
    for (auto& column : columns) {
      for (auto& target : column.panels) {
        target.durationUs = durationUs;
        target.panUs = panUs;
      }
    }
  } else {
    panel.durationUs = durationUs;
    panel.panUs = panUs;
  }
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
    for (auto& panel : column.panels) panel.panUs = 0;
  if (trigger.mode == Mode::Single) plot.RequestConfigure(trigger);
}
void Scope::ResetLimits() {
  const double width = std::max(1.0, double(trigger.preUs) + trigger.postUs);
  for (auto& column : columns) {
    for (auto& panel : column.panels) {
      panel.durationUs = width;
      panel.panUs = 0;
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
  InputNumber("Level", draft.level);
  InputNumber("Hysteresis", draft.hysteresis);
  ImGui::InputScalar("Decimation (1:N)", ImGuiDataType_U32, &draft.decimation);
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("Store one sample in N. Trigger detection uses every sample.");
  InputNumber("Pre-trigger", draft.preUs, "s", 1e6);
  InputNumber("Post-trigger", draft.postUs, "s", 1e6);
  InputNumber("Holdoff", draft.holdoffUs, "s", 1e6);
  auto timeout    = draft.timeout.count();
  auto completion = draft.completionTimeout.count();
  if (InputNumber("Auto timeout", timeout, "s", 1000)) draft.timeout = std::chrono::milliseconds(timeout);
  if (InputNumber("Completion timeout", completion, "s", 1000)) draft.completionTimeout = std::chrono::milliseconds(completion);
  if (ImGui::Button("Apply / rearm")) {
    try {
      SetTrigger(draft);
    } catch (const std::invalid_argument&) { invalid = true; }
  }
  if (invalid) ImGui::TextUnformatted("Check trigger settings and use a decimation of at least 1.");
}
void Scope::LayoutControls(const std::string& saveKey, const std::string& loadKey) {
  const auto path = std::filesystem::path(layoutPath);
  ImGui::TextWrapped("%s", path.filename().string().c_str());
  if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", layoutPath.c_str());
  if (ImGui::Button("Save Layout")) {
    IGFD::FileDialogConfig config;
    config.path = path.has_parent_path() ? path.parent_path().string() : ".";
    config.fileName = path.filename().string();
    config.flags = ImGuiFileDialogFlags_Modal | ImGuiFileDialogFlags_ConfirmOverwrite;
    ImGuiFileDialog::Instance()->OpenDialog(saveKey, "Save Layout", ".json", config);
  }
  ImGui::SameLine();
  if (ImGui::Button("Load Layout")) {
    IGFD::FileDialogConfig config;
    config.path = path.has_parent_path() ? path.parent_path().string() : ".";
    config.flags = ImGuiFileDialogFlags_Modal;
    ImGuiFileDialog::Instance()->OpenDialog(loadKey, "Load Layout", ".json", config);
  }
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
    ImGui::DragFloat("Width", &column.width, 0.01f, 0.1f, 10, "%.5g", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoRoundToFormat);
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
      ImGui::DragFloat("Height", &panel.height, 0.01f, 0.1f, 10, "%.5g", ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_NoRoundToFormat);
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
    ImGui::Text("Start %.5g s", *frame.originUs / 1e6);
  }
  if (frame.triggerUs) {
    ImGui::SameLine();
    ImGui::Text("Trigger %.5g s", *frame.triggerUs / 1e6);
  }
  bool link = linked;
  if (ImGui::Checkbox("Link time axes", &link)) SetLinked(link);
  const auto spanControl = [&](const Panel& panel) {
    ImGui::PushID(int(panel.id));
    const auto range  = VisibleRange(panel.id);
    double spanUs = range.max - range.min;
    ImGui::SetNextItemWidth(105);
    if (InputNumber("Span", spanUs, "s", 1e6, true)) SetSpan(panel.id, spanUs);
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
  const auto suffix = std::to_string(ImGui::GetID("Layout"));
  const auto saveKey = "Save layout##" + suffix;
  const auto loadKey = "Load layout##" + suffix;
  if (ImGui::BeginPopup("Layout")) {
    LayoutControls(saveKey, loadKey);
    ImGui::EndPopup();
  }
  auto* dialog = ImGuiFileDialog::Instance();
  for (const auto& key : {saveKey, loadKey}) {
    if (!dialog->Display(key)) continue;
    const bool accepted = dialog->IsOk();
    const auto path = dialog->GetFilePathName();
    dialog->Close();
    if (accepted && (key == saveKey ? SaveLayout(path) : LoadLayout(path))) layoutPath = path;
  }
  if (ImGui::BeginPopup("Trigger")) {
    TriggerControls();
    ImGui::EndPopup();
  }
  if (frame.timedOut) ImGui::TextUnformatted("Capture timed out");
  if (!frame.incomplete.empty()) {
    ImGui::TextUnformatted(frame.triggerUs ? "Trigger incomplete" : "Capture incomplete");
    if (ImGui::BeginItemTooltip()) {
      for (auto id : frame.incomplete) ImGui::TextUnformatted(plot.Signals()[id].name.c_str());
      ImGui::EndTooltip();
    }
  }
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
  const auto          window = VisibleRange(panel);
  const bool          live   = running && !frame.triggerUs;
  std::array<bool, 3> used{};
  for (const auto& channel : channels) {
    if (channel.visible && channel.panel == panel) used[channel.axis] = true;
  }
  for (int axis = 0; axis < 3; ++axis) {
    if (used[axis] && view.fit[axis] && !frame.traces.empty()) ImPlot::SetNextAxisToFit(ImAxis_Y1 + axis);
  }
  const double widthUs = window.max - window.min;
  const double unitUs = TimeUnit(widthUs);
  const Time origin = frame.triggerUs.value_or(frame.originUs.value_or(0));
  const char* label = unitUs == 1e6 ? "Elapsed (s)" : unitUs == 1000 ? "Elapsed (ms)" : "Elapsed (us)";
  char         title[150];
  std::snprintf(title, sizeof(title), "%s###scope", view.title.c_str());
  if (!ImPlot::BeginPlot(title, size)) return;
  if (frame.triggerUs) label = unitUs == 1e6 ? "From trigger (s)" : unitUs == 1000 ? "From trigger (ms)" : "From trigger (us)";
  ImPlotAxisFlags flags = ImPlotAxisFlags_NoMenus;
  if (!showTimeAxis) flags |= ImPlotAxisFlags_NoLabel | ImPlotAxisFlags_NoTickLabels | ImPlotAxisFlags_NoTickMarks;
  ImPlot::SetupAxis(ImAxis_X1, showTimeAxis ? label : nullptr, flags);
  ImPlot::SetupAxisFormat(ImAxis_X1, FormatTick);
  ImPlot::SetupAxisLimits(ImAxis_X1, (window.min - origin) / unitUs, (window.max - origin) / unitUs, ImPlotCond_Always);
  ImPlot::SetupLegend(ImPlotLocation_NorthWest, ImPlotLegendFlags_NoButtons);
  for (int axis = 0; axis < 3; ++axis) {
    if (!used[axis] && axis != 0) continue;
    const auto flags = axis ? ImPlotAxisFlags_AuxDefault : ImPlotAxisFlags_None;
    ImPlot::SetupAxis(ImAxis_Y1 + axis, nullptr, flags | ImPlotAxisFlags_RangeFit);
    ImPlot::SetupAxisFormat(ImAxis_Y1 + axis, FormatTick);
    auto& range = view.vertical[axis];
    ImPlot::SetupAxisLinks(ImAxis_Y1 + axis, &range.min, &range.max);
  }
  const auto pixels = std::size_t(std::max(1.0f, ImPlot::GetPlotSize().x));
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
  if (ImPlot::IsPlotHovered() || ImPlot::IsAxisHovered(ImAxis_X1)) {
    const auto& io = ImGui::GetIO();
    const auto& input = ImPlot::GetInputMap();
    if (io.MouseWheel && (io.KeyMods & input.ZoomMod) == input.ZoomMod) {
      const double factor = std::pow(1 + 2 * input.ZoomRate, -io.MouseWheel);
      SetSpan(panel, std::clamp(widthUs * factor, 1.0, double(std::numeric_limits<Time>::max())));
    } else if (!live && ImGui::IsMouseDragging(input.Pan) && io.MouseDelta.x) {
      const double shift = -io.MouseDelta.x * widthUs / pixels;
      const double anchor = frame.triggerUs ? double(*frame.triggerUs) - widthUs / 2 : double(frame.endUs) - widthUs;
      const double start = std::clamp(window.min + shift, double(frame.beginUs), std::max(double(frame.beginUs), double(frame.endUs) - widthUs));
      SetNavigation(view, view.durationUs, start - anchor);
    }
  }
  ImPlot::EndPlot();
}
void Scope::Draw(ImVec2 size) {
  ImGui::PushID(this);
  if (running && plot.TryTake(frame)) {
    for (auto& trace : traces) trace.pixels = 0;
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

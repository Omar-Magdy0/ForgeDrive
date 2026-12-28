#include "RtPlotImGui.h"
#include <cmath>
#include <fstream>
#include <glaze/json/read.hpp>
#include <glaze/json/write.hpp>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
namespace RtPlot {
namespace {
struct PlotConfig {
  PlotId               id;
  std::string          title;
  float                height;
  double               durationUs;
  std::array<Range, 3> vertical;
  std::array<bool, 3>  fit;
};
struct ColumnConfig {
  ColumnId                id;
  float                   width;
  std::vector<PlotConfig> plots;
};
struct SignalConfig {
  std::string          key;
  PlotId               plot;
  int                  axis;
  bool                 visible;
  std::array<float, 4> color;
};
struct TriggerConfig {
  std::string   source;
  int           mode;
  int           edge;
  double        level;
  double        hysteresis;
  Time          preUs;
  Time          postUs;
  Time          holdoffUs;
  std::int64_t  timeoutMs;
  std::int64_t  completionTimeoutMs;
  std::uint32_t decimation;
  bool          operator==(const TriggerConfig&) const = default;
};
struct Workspace {
  int                       version = 1;
  bool                      linked;
  std::vector<ColumnConfig> columns;
  std::vector<SignalConfig> signals;
  TriggerConfig             trigger;
};
TriggerConfig Encode(const Settings& settings, const std::string& source) {
  return {source,
          int(settings.mode),
          int(settings.edge),
          settings.level,
          settings.hysteresis,
          settings.preUs,
          settings.postUs,
          settings.holdoffUs,
          settings.timeout.count(),
          settings.completionTimeout.count(),
          settings.decimation};
}
void Require(bool valid, const char* message) {
  if (!valid) throw std::invalid_argument(message);
}
bool ValidWeight(float weight) { return weight >= 0.1f && weight <= 10; }
bool ValidKey(const std::string& key) { return !key.empty() && key.size() <= 1024 && key.find('\0') == std::string::npos; }
} // namespace
std::string Scope::SignalKey(std::size_t id) const {
  const auto& signal = plot.Signals().at(id);
  return signal.key.empty() ? signal.name : signal.key;
}
bool Scope::SaveLayout(const std::string& path) {
  try {
    Workspace data{};
    data.linked = linked;
    for (const auto& column : columns) {
      auto& target = data.columns.emplace_back(ColumnConfig{column.id, column.width, {}});
      for (const auto& panel : column.panels) target.plots.push_back({panel.id, panel.title, panel.height, panel.durationUs, panel.vertical, panel.fit});
    }
    std::set<std::string> keys;
    const auto            append = [&](std::string key, const Channel& channel) {
      Require(ValidKey(key) && keys.insert(key).second, "Signal keys must be unique and nonempty");
      const auto& color = channel.color;
      data.signals.push_back({std::move(key), channel.panel, channel.axis, channel.visible, {color.x, color.y, color.z, color.w}});
    };
    for (std::size_t id = 0; id < channels.size(); ++id) append(SignalKey(id), channels[id]);
    for (const auto& entry : unresolved) append(entry.key, entry.channel);
    data.trigger = missingSource.empty() ? Encode(trigger, SignalKey(trigger.source)) : Encode(missingTrigger, missingSource);
    std::string json;
    Require(!glz::write<glz::opts{.prettify = true}>(data, json), "Cannot encode layout");
    std::ofstream output(path, std::ios::binary);
    output << json << '\n';
    output.close();
    Require(bool(output), "Cannot write layout");
    layoutError.clear();
    return true;
  } catch (const std::exception& error) {
    layoutError = error.what();
    return false;
  }
}
bool Scope::LoadLayout(const std::string& path) {
  try {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    const auto    size = input.tellg();
    Require(size > 0 && size <= 1024 * 1024, "Missing, empty or oversized layout");
    std::string json(static_cast<std::size_t>(size), '\0');
    input.seekg(0);
    Require(bool(input.read(json.data(), size)), "Cannot read layout");
    Workspace data{};
    Require(!glz::validate_json(json) && !glz::read<glz::opts{.error_on_missing_keys = true}>(data, json), "Invalid layout JSON");
    Require(data.version == 1, "Unsupported layout version");
    Require(!data.columns.empty() && data.columns.size() <= 64, "Invalid column count");
    std::vector<Column>   newColumns;
    std::set<ColumnId>    columnIds;
    std::set<PlotId>      panelIds;
    std::optional<PlotId> first;
    double                linkedDuration = 0;
    for (const auto& column : data.columns) {
      Require(column.id < std::numeric_limits<ColumnId>::max() && columnIds.insert(column.id).second && ValidWeight(column.width), "Invalid column");
      auto& target = newColumns.emplace_back(Column{column.id, column.width, {}});
      for (const auto& panel : column.plots) {
        Require(panel.id < std::numeric_limits<PlotId>::max() && panelIds.insert(panel.id).second && panelIds.size() <= 128, "Invalid plot ID or count");
        Require(panel.title.size() <= 128 && panel.title.find("##") == std::string::npos && panel.title.find('\0') == std::string::npos &&
                    ValidWeight(panel.height) && panel.durationUs >= 1 && panel.durationUs <= double(std::numeric_limits<Time>::max()),
                "Invalid plot settings");
        for (const auto& axis : panel.vertical) Require(axis.min < axis.max && std::isfinite(axis.max - axis.min), "Invalid vertical axis");
        if (!first) {
          first          = panel.id;
          linkedDuration = panel.durationUs;
        }
        Require(!data.linked || panel.durationUs == linkedDuration, "Inconsistent linked durations");
        const auto  end    = double(frame.endUs);
        const Range frozen = frame.triggerUs ? FitSpan(frame, panel.durationUs, *frame.triggerUs) : Range{end - panel.durationUs, end};
        target.panels.push_back({panel.id, panel.title, panel.height, panel.durationUs, panel.vertical, panel.fit, frozen});
      }
    }
    Require(first.has_value(), "Layout needs a plot");
    std::map<std::string, std::size_t> registry;
    auto                               newChannels = channels;
    for (std::size_t id = 0; id < channels.size(); ++id) {
      const auto key = SignalKey(id);
      Require(ValidKey(key) && registry.emplace(key, id).second, "Signal keys must be unique and nonempty");
      newChannels[id].panel   = *first;
      newChannels[id].visible = false;
    }
    std::set<std::string>   assigned;
    std::vector<Assignment> missing;
    for (const auto& item : data.signals) {
      Require(ValidKey(item.key) && assigned.insert(item.key).second && panelIds.contains(item.plot) && item.axis >= 0 && item.axis <= 2, "Invalid assignment");
      for (const auto value : item.color) Require(value >= 0 && value <= 1, "Invalid channel color");
      const Channel channel{item.visible, item.plot, item.axis, {item.color[0], item.color[1], item.color[2], item.color[3]}};
      auto          it = registry.find(item.key);
      if (it == registry.end() || !plot.Signals()[it->second].enabled) missing.push_back({item.key, channel});
      else newChannels[it->second] = channel;
    }
    const auto& t = data.trigger;
    Require(ValidKey(t.source) && t.mode >= 0 && t.mode <= int(Mode::Single) && t.edge >= 0 && t.edge <= int(Edge::Falling), "Invalid trigger");
    const auto source = registry.find(t.source);
    const bool absent = source == registry.end() || !plot.Signals()[source->second].enabled;
    Settings   settings{Mode(t.mode),
                        absent ? 0 : source->second,
                        Edge(t.edge),
                        t.level,
                        t.hysteresis,
                        t.preUs,
                        t.postUs,
                        t.holdoffUs,
                        std::chrono::milliseconds(t.timeoutMs),
                        std::chrono::milliseconds(t.completionTimeoutMs),
                        t.decimation};
    const auto saved = settings;
    if (absent) settings.mode = Mode::Free;
    std::string missingKey = absent ? t.source : "";
    if (Encode(settings, SignalKey(settings.source)) != Encode(trigger, SignalKey(trigger.source))) SetTrigger(settings);
    columns.swap(newColumns);
    channels.swap(newChannels);
    unresolved.swap(missing);
    missingSource.swap(missingKey);
    missingTrigger = saved;
    linked         = data.linked;
    nextPanel      = *panelIds.rbegin() + 1;
    nextColumn     = *columnIds.rbegin() + 1;
#ifdef FD_RTPLOT_HDF
    exportPanel = *first;
#endif
    layoutError.clear();
    return true;
  } catch (const std::exception& error) {
    layoutError = error.what();
    return false;
  }
}
} // namespace RtPlot

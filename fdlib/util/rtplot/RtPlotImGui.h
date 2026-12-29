#pragma once
#include "RtPlot.h"
#ifdef FD_RTPLOT_HDF
#include "RtPlotRecording.h"
#endif
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string_view>
#include <imgui.h>
namespace RtPlot {
struct DisplayNumber {
  char text[32]{};
  const char* c_str() const { return text; }
};
struct EngineeringPrefix {
  double factor;
  const char* symbol;
};
inline constexpr EngineeringPrefix Prefixes[] = {
    {1e18, "E"}, {1e15, "P"}, {1e12, "T"}, {1e9, "G"}, {1e6, "M"}, {1e3, "k"},
    {1, ""}, {1e-3, "m"}, {1e-6, "u"}, {1e-9, "n"}, {1e-12, "p"}};
inline DisplayNumber FormatNumber(double value, const char* unit = "", int digits = 5) {
  DisplayNumber result;
  const char* prefix = "";
  const double magnitude = std::abs(value);
  if (magnitude >= 1e-12 && magnitude < 1e21) {
    for (const auto& candidate : Prefixes) {
      if (magnitude < candidate.factor) continue;
      value /= candidate.factor;
      prefix = candidate.symbol;
      break;
    }
  }
  std::snprintf(result.text, sizeof result.text, "%.*g%s%s%s", digits, value, *unit ? " " : "", prefix, unit);
  return result;
}
inline DisplayNumber FormatCount(std::uint64_t count) {
  if (count >= 10000) return FormatNumber(double(count), "", 4);
  DisplayNumber result;
  std::snprintf(result.text, sizeof result.text, "%u", static_cast<unsigned>(count));
  return result;
}
inline std::optional<long double> ParseNumber(const char* text, std::string_view unit = {}, double ticks = 1) {
  char* end = nullptr;
  const long double amount = std::strtold(text, &end);
  if (end == text || !std::isfinite(amount)) return std::nullopt;
  while (*end == ' ') ++end;
  std::string_view suffix(end);
  if (suffix.empty()) return amount * ticks;
  if (suffix.size() < unit.size() || suffix.substr(suffix.size() - unit.size()) != unit) return std::nullopt;
  suffix.remove_suffix(unit.size());
  for (const auto& prefix : Prefixes) {
    if (suffix == prefix.symbol) return amount * (prefix.factor * ticks);
  }
  return std::nullopt;
}
using PlotId   = std::uint32_t;
using ColumnId = std::uint32_t;
struct Channel {
  bool   visible = true;
  PlotId panel   = 0;
  int    axis    = 0;
  ImVec4 color;
};
class Scope {
public:
  explicit Scope(Plot& plot, std::size_t panels = 1, Settings settings = {});
#ifdef FD_RTPLOT_HDF
  explicit Scope(Recording& recording, std::size_t panels = 1, Settings settings = {});
  bool captureOnly = false;
  bool ExportCapture(const std::string& path, const std::vector<bool>& selected, std::optional<PlotId> panel = std::nullopt);
#endif
  void               Draw(ImVec2 size = {});
  void               SetRunning(bool enabled);
  bool               Running() const { return running; }
  void               SetLinked(bool enabled);
  bool               Linked() const { return linked; }
  void               SetChannel(std::size_t id, Channel channel);
  const Channel&     GetChannel(std::size_t id) const { return channels.at(id); }
  void               SetTrigger(Settings settings);
  const Settings&    Trigger() const { return trigger; }
  Range              VisibleRange(PlotId panel) const;
  void               SetSpan(PlotId panel, double durationUs);
  void               SetVertical(PlotId panel, int axis, Range range);
  Range              GetVertical(PlotId panel, int axis) const;
  void               Autoscale();
  void               ResetLimits();
  void               Clear();
  const Frame&       Snapshot() const { return frame; }
  ColumnId           AddColumn();
  PlotId             AddPlot(ColumnId column);
  bool               RemoveColumn(ColumnId column);
  bool               RemovePlot(PlotId panel);
  void               MovePlot(PlotId panel, ColumnId column, std::size_t position);
  void               SetTitle(PlotId panel, std::string title);
  bool               SaveLayout(const std::string& path);
  bool               LoadLayout(const std::string& path);
  const std::string& LayoutError() const { return layoutError; }
private:
  struct Panel {
    PlotId               id;
    std::string          title;
    float                height     = 1;
    double               durationUs = 100000;
    std::array<Range, 3> vertical{{{-1, 1}, {-1, 1}, {-1, 1}}};
    std::array<bool, 3>  fit{{true, true, true}};
    double               panUs = 0;
  };
  struct Column {
    ColumnId           id;
    float              width = 1;
    std::vector<Panel> panels;
  };
  struct Assignment {
    std::string key;
    Channel     channel;
  };
  struct Trace {
    std::string        label;
    std::vector<Point> points;
    Range              window{};
    std::size_t        pixels = 0;
  };
  std::size_t  PlotCount() const;
  Column&      FindColumn(ColumnId id);
  const Panel& FindPanel(PlotId id) const;
  Panel&       FindPanel(PlotId id);
  const Panel& FirstPanel() const;
  std::string  SignalKey(std::size_t id) const;
  void         SetNavigation(Panel& panel, double durationUs, double panUs);
  void         LayoutControls(const std::string& saveKey, const std::string& loadKey);
  void         Controls();
  void         TriggerControls();
  void         DrawPanel(Panel& panel, ImVec2 size, bool showTimeAxis);
#ifdef FD_RTPLOT_HDF
  void              RecordingControls();
  Recording*        recording = nullptr;
  std::vector<bool> selected;
  int bufferMiB = 64;
  char              destination[1024] = "signals.h5";
  std::string       lastExport;
  PlotId            exportPanel = 0;
#endif
  Plot&                   plot;
  Frame                   frame;
  Settings                trigger;
  Settings                draft;
  std::vector<Column>     columns;
  std::vector<Channel>    channels;
  std::vector<Trace>      traces;
  std::vector<Assignment> unresolved;
  std::string             missingSource;
  Settings                missingTrigger;
  ColumnId                nextColumn       = 0;
  PlotId                  nextPanel        = 0;
  std::string             layoutPath = "layout.json";
  std::string             layoutError;
  bool                    running = true;
  bool                    linked  = true;
  bool                    invalid = false;
};
} // namespace RtPlot

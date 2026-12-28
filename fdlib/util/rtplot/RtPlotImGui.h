#pragma once
#include "RtPlot.h"
#ifdef FD_RTPLOT_HDF
#include "RtPlotRecording.h"
#endif
#include <array>
#include <imgui.h>
namespace RtPlot {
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
    Range                frozen{};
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
  static Range FitSpan(const Frame& frame, double width, double center);
  void         SetViewport(Panel& panel, Range range);
  void         LayoutControls();
  void         Controls();
  void         TriggerControls();
  void         DrawPanel(Panel& panel, ImVec2 size, bool showTimeAxis);
#ifdef FD_RTPLOT_HDF
  void              RecordingControls();
  Recording*        recording = nullptr;
  std::vector<bool> selected;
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
  char                    layoutPath[1024] = "layout.json";
  std::string             layoutError;
  bool                    running = true;
  bool                    linked  = true;
  bool                    invalid = false;
};
} // namespace RtPlot

#pragma once
#include "RtPlot.h"
#ifdef FD_RTPLOT_HDF
#include "RtPlotRecording.h"
#endif
#include <array>
#include <imgui.h>
namespace RtPlot {
enum class Layout { Stacked, SideBySide };
struct Channel {
  bool        visible = true;
  std::size_t panel   = 0;
  int         axis    = 0;
  ImVec4      color;
};
class Scope {
public:
  explicit Scope(Plot& plot, std::size_t panels = 1, Settings settings = {});
#ifdef FD_RTPLOT_HDF
  explicit Scope(Recording& recording, std::size_t panels = 1, Settings settings = {});
  bool captureOnly = false;
  bool ExportCapture(const std::string& path, const std::vector<bool>& selected, std::size_t panel = 0);
#endif
  void            Draw(ImVec2 size = {});
  void            SetRunning(bool enabled) { running = enabled; }
  bool            Running() const { return running; }
  void            SetLayout(Layout arrangement) { layout = arrangement; }
  void            SetLinked(bool enabled);
  bool            Linked() const { return linked; }
  void            SetChannel(std::size_t id, Channel channel);
  const Channel&  GetChannel(std::size_t id) const { return channels.at(id); }
  void            SetTrigger(Settings settings);
  const Settings& Trigger() const { return trigger; }
  void            SetTime(std::size_t panel, Range range);
  Range           GetTime(std::size_t panel) const;
  void            SetFollow(std::size_t panel, bool enabled);
  bool            Following(std::size_t panel) const;
  void            SetWindow(std::size_t panel, double widthUs);
  void            SetVertical(std::size_t panel, int axis, Range range);
  Range           GetVertical(std::size_t panel, int axis) const;
  void            Autoscale();
  void            ResetLimits();
  void            Clear();
  const Frame&    Snapshot() const { return frame; }
private:
  struct Panel {
    Range                time{-100000, 0};
    bool                 follow = true;
    std::array<Range, 3> vertical{{{-1, 1}, {-1, 1}, {-1, 1}}};
    std::array<bool, 3>  fit{{true, true, true}};
  };
  struct Trace {
    std::string        label;
    std::vector<Point> points;
    Range              window{};
    std::size_t        pixels = 0;
  };
  std::size_t TimePanel(std::size_t panel) const;
#ifdef FD_RTPLOT_HDF
  void              RecordingControls();
  Recording*        recording = nullptr;
  std::vector<bool> selected;
  char              destination[1024] = "signals.h5";
  std::string       lastExport;
  int               exportPanel = 0;
#endif
  void                 Controls();
  void                 TriggerControls();
  void                 DrawPanel(std::size_t panel, ImVec2 size);
  Plot&                plot;
  Frame                frame;
  Settings             trigger;
  Settings             draft;
  std::vector<Panel>   panels;
  std::vector<Channel> channels;
  std::vector<Trace>   traces;
  Layout               layout  = Layout::Stacked;
  bool                 running = true;
  bool                 linked  = true;
  bool                 invalid = false;
};
} // namespace RtPlot

#pragma once
#include <array>
#include <chrono>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <vector>
namespace RtPlot {
using Time = std::int64_t;
struct Sample {
  Time   timeUs;
  double value;
  bool   gapBefore = false;
};
struct Range {
  double min;
  double max;
};
struct Point {
  Time   timeUs;
  double value;
};
void Reduce(const std::vector<Sample>& samples, Range window, std::size_t pixels, std::vector<Point>& output);
struct Signal {
  std::string name;
  std::string unit;
  std::size_t capacity;
  bool        enabled = true;
  // Optional persistent identity for duplicate or changing display names.
  std::string key{};
};
enum class Delivery { Independent, Shared };
enum class Mode { Free, Auto, Normal, Single };
enum class Edge { Rising, Falling };
struct Settings {
  Mode                      mode       = Mode::Free;
  std::size_t               source     = 0;
  Edge                      edge       = Edge::Rising;
  double                    level      = 0;
  double                    hysteresis = 0;
  Time                      preUs      = 100000;
  Time                      postUs     = 0;
  Time                      holdoffUs  = 0;
  std::chrono::milliseconds timeout{500};
  std::chrono::milliseconds completionTimeout{500};
  std::uint32_t             decimation = 1;
};
struct Frame {
  std::optional<Time>              originUs;
  Time                             beginUs = 0;
  Time                             endUs   = 0;
  std::optional<Time>              triggerUs;
  std::vector<std::vector<Sample>> traces;
  std::vector<std::size_t>         incomplete;
  bool                             timedOut   = false;
  std::uint32_t                    decimation = 1;
};
class Plot {
public:
  // Called synchronously for accepted rows before acquisition decimation.
  // Shared rows use ID zero and contain all values. Independent rows contain one value.
  using RawSink = std::function<void(std::size_t, Time, const double*, bool)>;
  bool     AttachRaw(RawSink sink);
  void     DetachRaw();
  Delivery DeliveryMode() const { return delivery; }
  explicit Plot(std::vector<Signal> signals, Delivery delivery = Delivery::Independent);
  const std::vector<Signal>& Signals() const { return signals; }
  bool                       Push(std::size_t id, Sample sample) { return Push(id, &sample, 1); }
  bool                       Push(std::size_t id, const Sample* samples, std::size_t count);
  bool                       PushRow(Time timeUs, const double* values, std::size_t count, bool gapBefore = false);
  bool                       AdvanceTime(Time nowUs);
  void                       Reset();
  void                       Configure(Settings config);
  void                       RequestConfigure(Settings settings);
  void                       Read(std::size_t id, Time beginUs, Time endUs, std::vector<Sample>& output) const;
  bool                       Update(Frame& output);
  bool                       Snapshot(Frame& output);
  std::string                CaptureStatus() const;
  bool                       SnapshotTrigger(Frame& output);
  bool                       Publish();
  bool                       TryTake(Frame& output);
private:
  // One active capture, one unread capture and one being copied by the consumer.
  static constexpr std::size_t CaptureSlots = 3;
  struct Capture {
    std::size_t slot;
    Time        triggerUs;
    bool        timedOut = false;
  };
  struct Window {
    std::size_t first      = 0;
    std::size_t end        = 0;
    bool        incomplete = false;
  };
  struct History {
    std::vector<Time>                times;
    std::vector<double>              values;
    std::vector<bool>                gaps;
    std::size_t                      width;
    std::size_t                      capacity;
    std::optional<Time>              latest;
    std::uint32_t                    skip      = 0;
    std::size_t                      next      = 0;
    std::size_t                      first     = 0;
    std::size_t                      viewFirst = 0;
    std::size_t                      viewEnd   = 0;
    std::array<Window, CaptureSlots> captures;
    History(std::size_t capacity, std::size_t width);
    std::size_t Slot(std::size_t index) const;
    std::size_t Bound(Time timeUs, bool upper) const;
    void        SaveEvicted(std::size_t captureSlot);
  };
  void                       Validate(const Settings& settings) const;
  void                       Apply(Settings settings);
  void                       ApplyPending();
  void                       Progress(Time nowUs);
  void                       Append(std::size_t id, Time timeUs, const double* values, bool gapBefore);
  void                       Observe(Sample sample);
  void                       Complete();
  bool                       Build(Frame& output, bool snapshot = false);
  const std::vector<Signal>  signals;
  const Delivery             delivery;
  std::vector<History>       histories;
  mutable std::mutex         mutex;
  std::mutex                 producer;
  RawSink                    rawSink;
  std::mutex                 processing;
  std::mutex                 publication;
  std::optional<Settings>    requested;
  Frame                      scratch;
  Frame                      published;
  bool                       available = false;
  Settings                   config;
  std::optional<Time>        nowUs;
  std::optional<Time>        originUs;
  std::optional<Time>        autoSince;
  std::optional<Capture>     active;
  std::optional<Capture>     ready, single;
  std::optional<std::size_t> reading;
  bool                       armed = false;
  bool                       held  = false;
  std::optional<Time>        previous;
  std::size_t                revision  = 0;
  std::size_t                displayed = 0;
};
} // namespace RtPlot

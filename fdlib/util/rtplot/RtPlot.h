#pragma once
#include <chrono>
#include <cstdint>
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
  double timeUs;
  double value;
};
void Reduce(const std::vector<Sample>& samples, Range window, std::size_t pixels, std::vector<Point>& output);
struct Signal {
  std::string name;
  std::string unit;
  std::size_t capacity;
  bool        enabled = true;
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
};
struct Frame {
  Time                             beginUs = 0;
  Time                             endUs   = 0;
  std::optional<Time>              triggerUs;
  std::vector<std::vector<Sample>> traces;
  std::vector<std::size_t>         incomplete;
  bool                             timedOut = false;
};
class Plot {
public:
  using Clock = std::chrono::steady_clock;
  explicit Plot(std::vector<Signal> signals, Delivery delivery = Delivery::Independent);
  const std::vector<Signal>& Signals() const { return signals; }
  bool                       Push(std::size_t id, Sample sample, Clock::time_point now = Clock::now()) { return Push(id, &sample, 1, now); }
  bool                       Push(std::size_t id, const Sample* samples, std::size_t count, Clock::time_point now = Clock::now());
  bool                       PushRow(Time timeUs, const double* values, std::size_t count, bool gapBefore = false, Clock::time_point now = Clock::now());
  void                       Reset();
  void                       Configure(Settings config, Clock::time_point now = Clock::now());
  void                       RequestConfigure(Settings settings);
  void                       Read(std::size_t id, Time beginUs, Time endUs, std::vector<Sample>& output) const;
  bool                       Update(Frame& output, Clock::time_point now = Clock::now());
  bool                       Publish(Clock::time_point now = Clock::now());
  bool                       TryTake(Frame& output);
private:
  struct History {
    std::vector<Time>   times;
    std::vector<double> values;
    std::vector<bool>   gaps;
    std::size_t         width;
    std::size_t         capacity;
    std::size_t         next         = 0;
    std::size_t         first        = 0;
    std::size_t         viewFirst    = 0;
    std::size_t         viewEnd      = 0;
    std::size_t         captureFirst = 0;
    std::size_t         captureEnd   = 0;
    bool                incomplete   = false;
    History(std::size_t capacity, std::size_t width);
    std::size_t Slot(std::size_t index) const;
    std::size_t Bound(Time timeUs, bool upper) const;
    bool        Ready(Time endUs) const;
  };
  void                      Validate(const Settings& settings) const;
  void                      Apply(Settings settings, Clock::time_point now);
  void                      Append(std::size_t id, Time timeUs, const double* values, bool gapBefore, Clock::time_point now);
  void                      Observe(Sample sample, Clock::time_point now);
  void                      Complete(Clock::time_point now);
  bool                      Build(Frame& output, Clock::time_point now);
  const std::vector<Signal> signals;
  const Delivery            delivery;
  std::vector<History>      histories;
  mutable std::mutex        mutex;
  std::mutex                producer;
  std::mutex                processing;
  std::mutex                publication;
  std::optional<Settings>   requested;
  Frame                     scratch;
  Frame                     published;
  bool                      available = false;
  Settings                  config;
  Clock::time_point         lastUpdate = Clock::now();
  Clock::time_point         started;
  bool                      armed    = false;
  bool                      held     = false;
  bool                      complete = false;
  bool                      timedOut = false;
  std::optional<Time>       trigger;
  std::optional<Time>       previous;
  std::size_t               revision  = 0;
  std::size_t               displayed = 0;
};
} // namespace RtPlot

#include "RtPlot.h"
#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>
namespace RtPlot {
void Reduce(const std::vector<Sample>& samples, Range window, std::size_t pixels, std::vector<Point>& output) {
  output.clear();
  if (!pixels || !(window.max > window.min) || !std::isfinite(window.max - window.min)) return;
  auto first = std::lower_bound(samples.begin(), samples.end(), window.min, [](const Sample& sample, double time) { return sample.timeUs < time; });
  auto end   = std::upper_bound(first, samples.end(), window.max, [](double time, const Sample& sample) { return time < sample.timeUs; });
  // Include the bracketing points for segments crossing the viewport edges.
  if (first != samples.begin()) --first;
  if (end != samples.end()) ++end;
  const auto column = [&](const Sample& sample) {
    const double fraction = (sample.timeUs - window.min) / (window.max - window.min);
    return std::floor(std::clamp(fraction, 0.0, 1.0) * pixels);
  };
  while (first != end) {
    if (first->gapBefore && !output.empty()) output.push_back({double(first->timeUs), std::numeric_limits<double>::quiet_NaN()});
    const auto pixel = column(*first);
    auto       low   = first;
    auto       high  = first;
    auto       next  = first + 1;
    while (next != end && !next->gapBefore && column(*next) == pixel) {
      if (next->value < low->value) low = next;
      if (next->value > high->value) high = next;
      ++next;
    }
    if (high < low) std::swap(low, high);
    auto last = first;
    output.push_back({double(first->timeUs), first->value});
    for (auto point : {low, high, next - 1}) {
      if (point != last) output.push_back({double(point->timeUs), point->value});
      last = point;
    }
    first = next;
  }
}
Plot::History::History(std::size_t capacity, std::size_t width) : width(width), capacity(capacity) {
  if (!capacity || capacity > values.max_size() / width / 2) throw std::invalid_argument("invalid capacity");
  times.resize(2 * capacity);
  gaps.resize(times.size());
  values.resize(times.size() * width);
}
Plot::Plot(std::vector<Signal> definitions, Delivery delivery) : signals(std::move(definitions)), delivery(delivery) {
  if (signals.empty()) throw std::invalid_argument("empty signal list");
  for (const auto& signal : signals) {
    if (delivery == Delivery::Independent) histories.emplace_back(signal.capacity, 1);
    else if (signal.capacity != signals.front().capacity || !signal.enabled)
      throw std::invalid_argument("shared rows require equal capacities and enabled signals");
  }
  if (delivery == Delivery::Shared) histories.emplace_back(signals.front().capacity, signals.size());
}
std::size_t Plot::History::Slot(std::size_t index) const { return index % capacity + (index < first ? capacity : 0); }
std::size_t Plot::History::Bound(Time timeUs, bool upper) const {
  auto low  = first;
  auto high = next;
  while (low < high) {
    const auto middle = low + (high - low) / 2;
    const auto time   = times[Slot(middle)];
    if (time < timeUs || (upper && time == timeUs)) low = middle + 1;
    else high = middle;
  }
  return low;
}
bool Plot::History::Ready(Time endUs) const { return next != first && times[Slot(next - 1)] >= endUs; }
void Plot::Read(std::size_t id, Time beginUs, Time endUs, std::vector<Sample>& output) const {
  if (id >= signals.size()) throw std::out_of_range("invalid signal ID");
  const auto& history = histories[delivery == Delivery::Shared ? 0 : id];
  const auto  column  = delivery == Delivery::Shared ? id : 0;
  output.clear();
  std::unique_lock lock(mutex);
  auto             index = history.Bound(beginUs, false);
  const auto       end   = history.Bound(endUs, true);
  while (index < end) {
    Sample chunk[128];
    if (index < history.first) break;
    const auto count = std::min(end - index, std::size(chunk));
    for (std::size_t i = 0; i < count; ++i) {
      const auto slot = history.Slot(index++);
      chunk[i]        = {history.times[slot], history.values[slot * history.width + column], history.gaps[slot]};
    }
    lock.unlock();
    output.insert(output.end(), chunk, chunk + count);
    lock.lock();
  }
}
void Plot::Reset() {
  std::lock_guard work(processing);
  std::lock_guard writer(producer);
  std::lock_guard lock(mutex);
  for (auto& history : histories) history.first = history.next;
  armed = false;
  trigger.reset();
  previous.reset();
  ++revision;
  std::lock_guard publish(publication);
  available = false;
}
void Plot::Validate(const Settings& settings) const {
  if (settings.source >= signals.size() || (settings.mode != Mode::Free && !signals[settings.source].enabled) || settings.preUs < 0 || settings.postUs < 0 ||
      settings.holdoffUs < 0 || settings.preUs > std::numeric_limits<Time>::max() - settings.postUs || settings.timeout.count() <= 0 ||
      settings.completionTimeout.count() <= 0 || !std::isfinite(settings.level) || !std::isfinite(settings.hysteresis) || settings.hysteresis < 0)
    throw std::invalid_argument("invalid plot settings");
}
void Plot::RequestConfigure(Settings settings) {
  Validate(settings);
  std::lock_guard lock(publication);
  requested = settings;
}
void Plot::Configure(Settings settings, Clock::time_point now) {
  Validate(settings);
  std::lock_guard work(processing);
  {
    std::lock_guard lock(publication);
    requested.reset();
  }
  Apply(settings, now);
}
void Plot::Apply(Settings settings, Clock::time_point now) {
  std::lock_guard writer(producer);
  std::lock_guard lock(mutex);
  config     = settings;
  lastUpdate = now;
  held = armed = false;
  trigger.reset();
  previous.reset();
  ++revision;
  std::lock_guard publish(publication);
  available = false;
}
void Plot::Observe(Sample sample, Clock::time_point now) {
  if (held || trigger || config.mode == Mode::Free) return;
  if (sample.gapBefore) armed = false;
  const double delta = config.edge == Edge::Rising ? sample.value - config.level : config.level - sample.value;
  if (delta < 0 && delta <= -config.hysteresis) armed = true;
  if (!armed || delta < 0) return;
  armed = false;
  if (previous && sample.timeUs - *previous < config.holdoffUs) return;
  trigger  = sample.timeUs;
  started  = now;
  complete = timedOut = false;
  for (auto& history : histories) {
    history.captureFirst = history.Bound(*trigger - config.preUs, false);
    history.captureEnd   = history.Bound(*trigger + config.postUs, true);
    history.incomplete   = false;
  }
}
void Plot::Complete(Clock::time_point now) {
  if (!trigger || complete) return;
  const auto endUs   = *trigger + config.postUs;
  const bool expired = now - started >= config.completionTimeout;
  for (std::size_t id = 0; id < histories.size(); ++id) {
    if (!signals[id].enabled || histories[id].Ready(endUs)) continue;
    if (!expired) return;
    timedOut                 = true;
    histories[id].incomplete = true;
  }
  complete = true;
}
void Plot::Append(std::size_t id, Time timeUs, const double* values, bool gapBefore, Clock::time_point now) {
  auto& history = histories[id];
  if (trigger && !complete && now - started >= config.completionTimeout) Complete(now);
  const auto slot = history.next % history.capacity;
  if (history.next - history.first == history.capacity) {
    // Preserve only capture rows that would otherwise be overwritten.
    if (trigger && history.first >= history.captureFirst && history.first < history.captureEnd) {
      const auto saved     = slot + history.capacity;
      history.times[saved] = history.times[slot];
      history.gaps[saved]  = history.gaps[slot];
      std::copy_n(history.values.data() + slot * history.width, history.width, history.values.data() + saved * history.width);
    }
    ++history.first;
  }
  history.times[slot] = timeUs;
  history.gaps[slot]  = gapBefore;
  std::copy_n(values, history.width, history.values.data() + slot * history.width);
  ++history.next;
  ++revision;
  if (trigger && !complete && timeUs <= *trigger + config.postUs) {
    if (timeUs < *trigger - config.preUs) {
      history.captureFirst = history.captureEnd = history.next;
    } else if (history.captureEnd - history.captureFirst < history.capacity) {
      ++history.captureEnd;
    } else {
      history.incomplete = true;
    }
  }
  if (delivery == Delivery::Shared || id == config.source) Observe({timeUs, values[delivery == Delivery::Shared ? config.source : 0], gapBefore}, now);
  if (trigger && !complete && timeUs >= *trigger + config.postUs) Complete(now);
}
bool Plot::Push(std::size_t id, const Sample* samples, std::size_t count, Clock::time_point now) {
  if (delivery != Delivery::Independent || id >= signals.size() || !signals[id].enabled || (!samples && count)) return false;
  for (std::size_t i = 0; i < count; ++i)
    if (samples[i].timeUs < 0 || !std::isfinite(samples[i].value) || (i && samples[i].timeUs < samples[i - 1].timeUs)) return false;
  std::lock_guard  writer(producer);
  std::unique_lock lock(mutex);
  const auto&      history = histories[id];
  if (count && id == config.source && samples[count - 1].timeUs > std::numeric_limits<Time>::max() - config.postUs) return false;
  if (count && history.next != history.first && samples[0].timeUs < history.times[history.Slot(history.next - 1)]) return false;
  for (std::size_t i = 0; i < count; ++i) {
    if (i && i % 128 == 0) {
      lock.unlock();
      lock.lock();
    }
    Append(id, samples[i].timeUs, &samples[i].value, samples[i].gapBefore, now);
  }
  return true;
}
bool Plot::PushRow(Time timeUs, const double* values, std::size_t count, bool gapBefore, Clock::time_point now) {
  if (delivery != Delivery::Shared || count != signals.size() || !values || timeUs < 0 ||
      !std::all_of(values, values + count, [](double value) { return std::isfinite(value); }))
    return false;
  std::lock_guard writer(producer);
  std::lock_guard lock(mutex);
  const auto&     history = histories.front();
  if (timeUs > std::numeric_limits<Time>::max() - config.postUs || (history.next != history.first && timeUs < history.times[history.Slot(history.next - 1)]))
    return false;
  Append(0, timeUs, values, gapBefore, now);
  return true;
}
bool Plot::Build(Frame& output, Clock::time_point now) {
  std::optional<Settings> pending;
  {
    std::lock_guard lock(publication);
    pending.swap(requested);
  }
  if (pending) Apply(*pending, now);
  std::unique_lock lock(mutex);
  if (held) return false;
  Complete(now);
  if (trigger && !complete) return false;
  if (!trigger) {
    if (revision == displayed) return false;
    if (config.mode != Mode::Free && (config.mode != Mode::Auto || now - lastUpdate < config.timeout)) return false;
  }
  const auto version = revision;
  Time       endUs   = 0;
  if (trigger) endUs = *trigger + config.postUs;
  else {
    for (const auto& history : histories)
      if (history.first != history.next) endUs = std::max(endUs, history.times[history.Slot(history.next - 1)]);
  }
  const Time beginUs = endUs - config.postUs - config.preUs;
  if (!trigger) {
    for (auto& history : histories) {
      history.viewFirst = history.Bound(beginUs, false);
      history.viewEnd   = history.Bound(endUs, true);
    }
  }
  output.triggerUs = trigger;
  output.timedOut  = trigger && timedOut;
  output.beginUs   = beginUs;
  output.endUs     = endUs;
  lock.unlock();
  output.traces.resize(signals.size());
  output.incomplete.clear();
  for (std::size_t id = 0; id < signals.size(); ++id) {
    auto& trace = output.traces[id];
    trace.clear();
    if (!signals[id].enabled) continue;
    const auto& history    = histories[delivery == Delivery::Shared ? 0 : id];
    const auto  column     = delivery == Delivery::Shared ? id : 0;
    auto        index      = output.triggerUs ? history.captureFirst : history.viewFirst;
    const auto  end        = output.triggerUs ? history.captureEnd : history.viewEnd;
    bool        incomplete = output.triggerUs && history.incomplete;
    trace.resize(end - index);
    std::size_t copied = 0;
    while (index < end) {
      lock.lock();
      if (!output.triggerUs && index < history.first) {
        incomplete = true;
        index      = std::min(end, history.first);
      }
      const auto limit = index + std::min<std::size_t>(128, end - index);
      while (index < limit) {
        const auto slot = history.Slot(index++);
        trace[copied++] = {history.times[slot], history.values[slot * history.width + column], history.gaps[slot]};
      }
      lock.unlock();
    }
    trace.resize(copied);
    if (incomplete) output.incomplete.push_back(id);
  }
  lock.lock();
  if (output.triggerUs) {
    previous = trigger;
    trigger.reset();
    held = config.mode == Mode::Single;
  }
  if (!output.triggerUs) displayed = version;
  lastUpdate = now;
  return true;
}
bool Plot::Update(Frame& output, Clock::time_point now) {
  std::lock_guard work(processing);
  return Build(output, now);
}
bool Plot::Publish(Clock::time_point now) {
  std::lock_guard work(processing);
  if (!Build(scratch, now)) return false;
  std::lock_guard lock(publication);
  std::swap(scratch, published);
  available = true;
  return true;
}
bool Plot::TryTake(Frame& output) {
  std::unique_lock lock(publication, std::try_to_lock);
  if (!lock || !available) return false;
  std::swap(output, published);
  available = false;
  return true;
}
} // namespace RtPlot

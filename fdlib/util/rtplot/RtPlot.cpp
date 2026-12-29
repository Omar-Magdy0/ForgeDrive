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
    if (first->gapBefore && !output.empty()) output.push_back({first->timeUs, std::numeric_limits<double>::quiet_NaN()});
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
    output.push_back({first->timeUs, first->value});
    for (auto point : {low, high, next - 1}) {
      if (point != last) output.push_back({point->timeUs, point->value});
      last = point;
    }
    first = next;
  }
}
Plot::History::History(std::size_t capacity, std::size_t width) : width(width), capacity(capacity) {
  if (!capacity || capacity > values.max_size() / width / (1 + CaptureSlots)) throw std::invalid_argument("invalid capacity");
  times.resize((1 + CaptureSlots) * capacity);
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
std::size_t Plot::History::Slot(std::size_t index) const { return index % capacity; }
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
  for (auto& history : histories) {
    history.first = history.next;
    history.latest.reset();
    history.skip = 0;
  }
  armed = false;
  nowUs.reset();
  originUs.reset();
  autoSince.reset();
  active.reset();
  ready.reset();
  single.reset();
  previous.reset();
  ++revision;
  std::lock_guard publish(publication);
  available = false;
}
void Plot::Validate(const Settings& settings) const {
  if (!settings.decimation || settings.source >= signals.size() || (settings.mode != Mode::Free && !signals[settings.source].enabled) || settings.preUs < 0 ||
      settings.postUs < 0 || settings.holdoffUs < 0 || settings.preUs > std::numeric_limits<Time>::max() - settings.postUs || settings.timeout.count() <= 0 ||
      settings.completionTimeout.count() <= 0 || !std::isfinite(settings.level) || !std::isfinite(settings.hysteresis) || settings.hysteresis < 0)
    throw std::invalid_argument("invalid plot settings");
}
void Plot::RequestConfigure(Settings settings) {
  Validate(settings);
  std::lock_guard lock(mutex);
  requested = settings;
}
void Plot::Configure(Settings settings) {
  Validate(settings);
  std::lock_guard work(processing);
  std::lock_guard writer(producer);
  std::lock_guard lock(mutex);
  requested.reset();
  Apply(settings);
}
void Plot::ApplyPending() {
  if (!requested) return;
  Apply(*requested);
  requested.reset();
}
void Plot::Apply(Settings settings) {
  if (config.decimation != settings.decimation) {
    for (auto& history : histories) {
      history.first = history.next;
      history.skip  = 0;
    }
  }
  config    = settings;
  autoSince = nowUs;
  held = armed = false;
  active.reset();
  ready.reset();
  single.reset();
  previous.reset();
  ++revision;
  std::lock_guard publish(publication);
  available = false;
}
bool Plot::AdvanceTime(Time timeUs) {
  std::lock_guard writer(producer);
  std::lock_guard lock(mutex);
  if (timeUs < 0 || (nowUs && timeUs < *nowUs)) return false;
  ApplyPending();
  Progress(timeUs);
  return true;
}
void Plot::Progress(Time timeUs) {
  if (nowUs && timeUs <= *nowUs) return;
  nowUs = timeUs;
  if (!originUs) originUs = timeUs;
  if (!autoSince) autoSince = timeUs;
  if (active && (*nowUs - active->triggerUs) / 1000 >= config.completionTimeout.count()) Complete();
}
void Plot::Observe(Sample sample) {
  if (held || active || config.mode == Mode::Free) return;
  if (sample.gapBefore) armed = false;
  const double delta = config.edge == Edge::Rising ? sample.value - config.level : config.level - sample.value;
  if (delta < 0 && delta <= -config.hysteresis) armed = true;
  if (!armed || delta < 0) return;
  armed = false;
  if (previous && sample.timeUs - *previous < config.holdoffUs) return;
  previous         = sample.timeUs;
  std::size_t slot = 0;
  while ((ready && ready->slot == slot) || reading == slot) ++slot;
  active = Capture{slot, sample.timeUs};
  for (auto& history : histories) {
    history.captures[slot] = {history.Bound(sample.timeUs - config.preUs, false), history.Bound(sample.timeUs + config.postUs, true)};
  }
}
void Plot::Complete() {
  if (!active) return;
  const auto endUs   = active->triggerUs + config.postUs;
  const bool expired = (*nowUs - active->triggerUs) / 1000 >= config.completionTimeout.count();
  for (std::size_t id = 0; id < histories.size(); ++id) {
    if (!signals[id].enabled || histories[id].latest >= endUs) continue;
    if (!expired) return;
    active->timedOut                                = true;
    histories[id].captures[active->slot].incomplete = true;
  }
  if (config.mode == Mode::Single) single = active;
  ready = active;
  active.reset();
  held      = config.mode == Mode::Single;
  autoSince = nowUs;
}
void Plot::History::SaveEvicted(std::size_t captureSlot) {
  const auto& window  = captures[captureSlot];
  const auto  evicted = next - capacity;
  if (evicted < window.first || evicted >= window.end) return;
  const auto slot  = evicted % capacity;
  const auto saved = slot + (captureSlot + 1) * capacity;
  times[saved]     = times[slot];
  gaps[saved]      = gaps[slot];
  std::copy_n(values.data() + slot * width, width, values.data() + saved * width);
}
bool Plot::AttachRaw(RawSink sink) {
  std::lock_guard lock(producer);
  if (!sink || rawSink) return false;
  rawSink = std::move(sink);
  return true;
}
void Plot::DetachRaw() {
  std::lock_guard lock(producer);
  rawSink = {};
}
void Plot::Append(std::size_t id, Time timeUs, const double* values, bool gapBefore) {
  auto& history = histories[id];
  if (rawSink) rawSink(id, timeUs, values, gapBefore);
  Progress(timeUs);
  history.latest = timeUs;
  ++revision;
  if (gapBefore) history.skip = 0;
  if (history.skip) {
    --history.skip;
  } else {
    history.skip    = config.decimation - 1;
    const auto slot = history.next % history.capacity;
    if (history.next >= history.capacity) {
      if (active) history.SaveEvicted(active->slot);
      if (ready) history.SaveEvicted(ready->slot);
      else if (single) history.SaveEvicted(single->slot);
      if (reading) history.SaveEvicted(*reading);
    }
    if (history.next - history.first == history.capacity) ++history.first;
    history.times[slot] = timeUs;
    history.gaps[slot]  = gapBefore;
    std::copy_n(values, history.width, history.values.data() + slot * history.width);
    ++history.next;
    if (active && timeUs <= active->triggerUs + config.postUs) {
      auto& window = history.captures[active->slot];
      if (timeUs < active->triggerUs - config.preUs) {
        window.first = window.end = history.next;
      } else if (window.end - window.first < history.capacity) {
        ++window.end;
      } else {
        window.incomplete = true;
      }
    }
  }
  if (delivery == Delivery::Shared || id == config.source) Observe({timeUs, values[delivery == Delivery::Shared ? config.source : 0], gapBefore});
  if (active) Complete();
}
bool Plot::Push(std::size_t id, const Sample* samples, std::size_t count) {
  if (delivery != Delivery::Independent || id >= signals.size() || !signals[id].enabled || (!samples && count)) return false;
  for (std::size_t i = 0; i < count; ++i)
    if (samples[i].timeUs < 0 || !std::isfinite(samples[i].value) || (i && samples[i].timeUs < samples[i - 1].timeUs)) return false;
  std::lock_guard  writer(producer);
  std::unique_lock lock(mutex);
  ApplyPending();
  const auto& history = histories[id];
  if (count && id == config.source && samples[count - 1].timeUs > std::numeric_limits<Time>::max() - config.postUs) return false;
  if (count && history.latest && samples[0].timeUs < *history.latest) return false;
  for (std::size_t i = 0; i < count; ++i) {
    if (i && i % 128 == 0) {
      lock.unlock();
      lock.lock();
    }
    Append(id, samples[i].timeUs, &samples[i].value, samples[i].gapBefore);
  }
  return true;
}
bool Plot::PushRow(Time timeUs, const double* values, std::size_t count, bool gapBefore) {
  if (delivery != Delivery::Shared || count != signals.size() || !values || timeUs < 0 ||
      !std::all_of(values, values + count, [](double value) { return std::isfinite(value); }))
    return false;
  std::lock_guard writer(producer);
  std::lock_guard lock(mutex);
  ApplyPending();
  const auto& history = histories.front();
  if (timeUs > std::numeric_limits<Time>::max() - config.postUs || (history.latest && timeUs < *history.latest)) return false;
  Append(0, timeUs, values, gapBefore);
  return true;
}
bool Plot::Build(Frame& output, bool snapshot) {
  std::unique_lock lock(mutex);
  if (!snapshot && requested) {
    // Never change the configuration partway through a producer batch.
    std::unique_lock writer(producer, std::try_to_lock);
    if (writer) ApplyPending();
  }
  if (snapshot && !active && !ready && !single && config.mode != Mode::Free) return false;
  if (!snapshot && !ready) {
    if (active || held || revision == displayed) return false;
    if (config.mode != Mode::Free && (config.mode != Mode::Auto || !autoSince || (*nowUs - *autoSince) / 1000 < config.timeout.count())) return false;
  }
  const auto          capture = snapshot && active ? active : snapshot && single ? single : ready;
  std::vector<Window> windows;
  if (capture) {
    if (snapshot) {
      windows.reserve(histories.size());
      for (const auto& history : histories) {
        auto window = history.captures[capture->slot];
        if (active && history.latest < capture->triggerUs + config.postUs) window.incomplete = true;
        windows.push_back(window);
      }
    } else ready.reset();
    reading = capture->slot;
  }
  const auto version = revision;
  Time       beginUs = 0;
  Time       endUs   = 0;
  if (capture) {
    beginUs = capture->triggerUs - config.preUs;
    endUs   = capture->triggerUs + config.postUs;
  } else {
    // A rolling snapshot exposes retained history independently of the GUI viewport.
    bool hasSamples = false;
    for (auto& history : histories) {
      history.viewFirst = history.first;
      history.viewEnd   = history.next;
      if (snapshot) windows.push_back({history.first, history.next});
      if (history.first == history.next) continue;
      const auto first = history.times[history.Slot(history.first)];
      beginUs          = hasSamples ? std::min(beginUs, first) : first;
      endUs            = std::max(endUs, *history.latest);
      hasSamples       = true;
    }
  }
  output.originUs   = originUs;
  output.triggerUs  = capture ? std::optional<Time>(capture->triggerUs) : std::nullopt;
  output.timedOut   = capture && capture->timedOut;
  output.decimation = config.decimation;
  output.beginUs    = beginUs;
  output.endUs      = endUs;
  lock.unlock();
  output.traces.resize(signals.size());
  output.incomplete.clear();
  for (std::size_t id = 0; id < signals.size(); ++id) {
    auto& trace = output.traces[id];
    trace.clear();
    if (!signals[id].enabled) continue;
    const auto   historyId  = delivery == Delivery::Shared ? 0 : id;
    const auto&  history    = histories[historyId];
    const auto   column     = delivery == Delivery::Shared ? id : 0;
    const Window window     = snapshot ? windows[historyId] : capture ? history.captures[capture->slot] : Window{history.viewFirst, history.viewEnd};
    auto         index      = window.first;
    const auto   end        = window.end;
    bool         incomplete = window.incomplete;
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
        auto slot = index % history.capacity;
        if (capture && history.next - index > history.capacity) slot += (capture->slot + 1) * history.capacity;
        ++index;
        trace[copied++] = {history.times[slot], history.values[slot * history.width + column], history.gaps[slot]};
      }
      lock.unlock();
    }
    trace.resize(copied);
    if (incomplete) output.incomplete.push_back(id);
  }
  lock.lock();
  reading.reset();
  if (!capture && !snapshot) displayed = version;
  return true;
}
std::string Plot::CaptureStatus() const {
  std::lock_guard lock(mutex);
  if (requested) return "pending";
  if (active) return "capturing";
  if (single || ready) return "complete";
  return config.mode == Mode::Free ? "live" : "armed";
}
bool Plot::Snapshot(Frame& output) {
  std::lock_guard work(processing);
  return Build(output, true);
}
bool Plot::SnapshotTrigger(Frame& output) {
  std::lock_guard work(processing);
  {
    std::lock_guard lock(mutex);
    if (!active && !ready && !single) return false;
  }
  return Build(output, true);
}
bool Plot::Update(Frame& output) {
  std::lock_guard work(processing);
  return Build(output);
}
bool Plot::Publish() {
  std::lock_guard work(processing);
  if (!Build(scratch)) return false;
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

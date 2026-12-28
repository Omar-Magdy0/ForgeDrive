#include "RtPlotRecording.h"
#include "HdfUtil.h"
#include <algorithm>
#include <atomic>
#include <limits>
namespace RtPlot {
namespace {
constexpr size_t BatchRows = 1024;
struct Batch {
  size_t                       group = 0;
  std::vector<size_t>          ids;
  std::vector<HdfUtil::Column> columns;
  bool                         gap = false;
  std::optional<Time>          previous;
};
} // namespace
struct Recording::Session {
  HdfUtil::Recorder     recorder;
  std::vector<Batch>    batches;
  std::atomic<uint64_t> dropped{0};
  std::atomic<bool>     failed{false};
  const bool            shared;
  const bool            exporting;
  std::string           error;
  Session(const Plot& plot, bool exporting) : shared(plot.DeliveryMode() == Delivery::Shared), exporting(exporting) {}
  bool Open(const Plot& plot, const std::string& path, const std::vector<bool>& selected, bool overwrite, const Frame* frame = nullptr, size_t queueBytes = 0) {
    const auto& signals = plot.Signals();
    if (selected.size() != signals.size() || std::none_of(selected.begin(), selected.end(), [](bool on) { return on; })) {
      error = "Select at least one signal";
      return false;
    }
    HdfUtil::Options options;
    options.batchRows = options.chunkRows = BatchRows;
    options.synchronous = exporting;
    options.queueBatches = 32;
    options.queueBytes = queueBytes;
    options.deflate                       = exporting ? 3 : 0;
    options.overwrite                     = overwrite;
    options.metadata["source"]            = "rtplot";
    options.metadata["mode"]              = exporting ? "capture" : "continuous";
    if (frame) {
      options.metadata["decimation"] = std::to_string(frame->decimation);
      if (frame->triggerUs) options.metadata["trigger_us"] = std::to_string(*frame->triggerUs);
      options.metadata["timed_out"] = frame->timedOut ? "true" : "false";
    }
    std::vector<HdfUtil::Group> groups;
    batches.resize(shared ? 1 : signals.size());
    for (size_t id = 0; id < signals.size(); ++id) {
      if (!selected[id]) continue;
      if (!signals[id].enabled) {
        error = "Disabled signal selected";
        return false;
      }
      auto& batch = batches[shared ? 0 : id];
      if (batch.ids.empty()) {
        batch.group = groups.size();
        groups.push_back({shared ? "shared" : "channel_" + std::to_string(id), {}});
      }
      batch.ids.push_back(id);
      auto name = "signal_" + std::to_string(id);
      groups[batch.group].signals.push_back({name, signals[id].unit, static_cast<const double*>(nullptr)});
      options.metadata[name] = signals[id].name;
      if (frame && std::find(frame->incomplete.begin(), frame->incomplete.end(), id) != frame->incomplete.end())
        options.metadata[name + "_incomplete"] = "true";
    }
    for (auto& batch : batches) {
      if (batch.ids.empty()) continue;
      batch.columns.resize(batch.ids.size() + 1);
      groups[batch.group].signals.push_back({"gap_before", "1", static_cast<const uint8_t*>(nullptr)});
    }
    if (recorder.Open(path, groups, options)) return true;
    error = recorder.Error();
    return false;
  }
  void Append(size_t id, Time timeUs, const double* values, bool gap) {
    auto& batch = batches[id];
    if (batch.ids.empty() || failed) return;
    if (timeUs < 0 || timeUs > std::numeric_limits<int64_t>::max() / 1000) {
      failed = true;
      return;
    }
    const int64_t timeNs    = timeUs * 1000;
    const uint8_t gapBefore = gap || batch.gap || (batch.previous && timeUs < *batch.previous);
    batch.previous          = timeUs;
    for (size_t i = 0; i < batch.ids.size(); ++i) batch.columns[i] = values + (shared ? batch.ids[i] : 0);
    batch.columns.back() = &gapBefore;
    const auto result    = recorder.Append(batch.group, &timeNs, 1, batch.columns.data(), batch.columns.size());
    batch.gap            = result == HdfUtil::Result::Full;
    if (batch.gap) {
      ++dropped;
    } else if (result != HdfUtil::Result::Accepted) failed = true;
  }
  bool Close() {
    if (!recorder.Close()) error = recorder.Error();
    else if (failed) error = "Recording failed or timestamp exceeds nanosecond range";
    return error.empty();
  }
};
Recording::Recording(Plot& source) : plot(source) {}
Recording::~Recording() { Stop(); }
bool Recording::Start(const std::string& path, const std::vector<bool>& selected, bool overwrite, size_t queueBytes) {
  if (session || Finalizing()) {
    error = "Already recording";
    return false;
  }
  auto next = std::make_unique<Session>(plot, false);
  if (!next->Open(plot, path, selected, overwrite, nullptr, queueBytes)) {
    error = next->error;
    return false;
  }
  if (!plot.AttachRaw([target = next.get()](size_t id, Time time, const double* values, bool gap) { target->Append(id, time, values, gap); })) {
    error = "Plot already has a raw sample consumer";
    return false;
  }
  session = std::move(next);
  started = std::chrono::steady_clock::now();
  elapsed = 0;
  dropped = 0;
  error.clear();
  return true;
}
void Recording::StopAsync() {
  if (!session) return;
  plot.DetachRaw();
  elapsed = Duration();
  finalStats = session->recorder.Stats();
  dropped = session->dropped;
  closing = std::async(std::launch::async, [target = std::move(session)]() mutable {
    target->Close();
    return std::move(target);
  });
}
bool Recording::Stop() {
  StopAsync();
  if (Finalizing()) {
    auto result = closing.get();
    finalStats = result->recorder.Stats();
    error = result->error;
  }
  return error.empty();
}
HdfUtil::Statistics Recording::Stats() const {
  return session ? session->recorder.Stats() : finalStats;
}
void Recording::Poll() {
  if (session && (session->failed || Stats().failed)) StopAsync();
  if (Finalizing() && closing.wait_for(std::chrono::seconds(0)) == std::future_status::ready) Stop();
}
bool     Recording::Active() const { return bool(session); }
uint64_t Recording::Dropped() const { return session ? session->dropped.load() : dropped; }
double   Recording::Duration() const { return session ? std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count() : elapsed; }
bool     Recording::Export(const std::string& path, const std::vector<bool>& selected, const Frame& frame, Range window, bool overwrite) {
  if (frame.traces.size() != plot.Signals().size() || (!frame.triggerUs && !(window.min < window.max))) {
    error = "No capture available";
    return false;
  }
  if (selected.size() != frame.traces.size()) {
    error = "Invalid signal selection";
    return false;
  }
  const auto inWindow   = [&](const Sample& sample) { return frame.triggerUs || (sample.timeUs >= window.min && sample.timeUs <= window.max); };
  std::vector<size_t> first(selected.size());
  bool hasSamples = false;
  for (size_t id = 0; id < selected.size(); ++id) {
    if (!selected[id]) continue;
    const auto& trace = frame.traces[id];
    first[id] = std::find_if(trace.begin(), trace.end(), inWindow) - trace.begin();
    hasSamples |= first[id] < trace.size();
  }
  if (!hasSamples) {
    error = "No selected samples in capture";
    return false;
  }
  Session output(plot, true);
  if (!output.Open(plot, path, selected, overwrite && !session, &frame)) {
    error = output.error;
    return false;
  }
  std::vector<int64_t> times(BatchRows);
  std::vector<uint8_t> gaps(BatchRows);
  std::vector<double> values;
  for (auto& batch : output.batches) {
    if (batch.ids.empty()) continue;
    const auto& trace = frame.traces[batch.ids.front()];
    values.resize(batch.ids.size() * BatchRows);
    for (size_t i = 0; i < batch.ids.size(); ++i) batch.columns[i] = values.data() + i * BatchRows;
    batch.columns.back() = gaps.data();
    size_t used = 0;
    const auto write = [&] {
      if (output.recorder.Append(batch.group, times.data(), used, batch.columns.data(), batch.columns.size()) != HdfUtil::Result::Accepted)
        output.failed = true;
      used = 0;
    };
    for (size_t row = first[batch.ids.front()]; row < trace.size(); ++row) {
      const auto& sample = trace[row];
      if (!inWindow(sample)) continue;
      if (sample.timeUs < 0 || sample.timeUs > std::numeric_limits<int64_t>::max() / 1000) {
        output.failed = true;
        break;
      }
      for (size_t i = 0; i < batch.ids.size(); ++i) {
        const auto& channel = frame.traces[batch.ids[i]];
        if (row >= channel.size() || channel[row].timeUs != sample.timeUs || channel[row].gapBefore != sample.gapBefore) {
          output.failed = true;
          break;
        }
        values[i * BatchRows + used] = channel[row].value;
      }
      if (output.failed) break;
      times[used] = sample.timeUs * 1000;
      gaps[used] = sample.gapBefore || (batch.previous && sample.timeUs < *batch.previous);
      batch.previous = sample.timeUs;
      if (++used == BatchRows) write();
      if (output.failed) break;
    }
    if (used && !output.failed) write();
    if (output.failed) break;
  }
  const bool ok = output.Close();
  error         = output.error;
  return ok;
}
} // namespace RtPlot

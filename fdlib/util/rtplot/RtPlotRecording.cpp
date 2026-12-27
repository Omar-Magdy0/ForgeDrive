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
  size_t                exportRows = 0;
  std::string           error;
  Session(const Plot& plot, bool exporting) : shared(plot.DeliveryMode() == Delivery::Shared), exporting(exporting) {}
  bool Open(const Plot& plot, const std::string& path, const std::vector<bool>& selected, bool overwrite, const Frame* frame = nullptr) {
    const auto& signals = plot.Signals();
    if (selected.size() != signals.size() || std::none_of(selected.begin(), selected.end(), [](bool on) { return on; })) {
      error = "Select at least one signal";
      return false;
    }
    HdfUtil::Options options;
    options.batchRows = options.chunkRows = BatchRows;
    options.queueBatches                  = 32;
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
      if (exporting) failed = true;
    } else if (result != HdfUtil::Result::Accepted) failed = true;
    if (exporting && !failed && ++exportRows == BatchRows) {
      if (!recorder.Flush()) failed = true;
      exportRows = 0;
    }
  }
  bool Close() {
    if (!recorder.Close()) error = recorder.Error();
    else if (exporting && dropped) error = "Capture export lost rows";
    else if (failed) error = "Recording failed or timestamp exceeds nanosecond range";
    return error.empty();
  }
};
Recording::Recording(Plot& source) : plot(source) {}
Recording::~Recording() { Stop(); }
bool Recording::Start(const std::string& path, const std::vector<bool>& selected, bool overwrite) {
  if (session) {
    error = "Already recording";
    return false;
  }
  auto next = std::make_unique<Session>(plot, false);
  if (!next->Open(plot, path, selected, overwrite)) {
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
bool Recording::Stop() {
  if (!session) return error.empty();
  plot.DetachRaw();
  elapsed       = Duration();
  const bool ok = session->Close();
  error         = session->error;
  dropped       = session->dropped;
  session.reset();
  return ok;
}
void Recording::Poll() {
  if (session && session->failed) Stop();
}
bool     Recording::Active() const { return bool(session); }
uint64_t Recording::Dropped() const { return session ? session->dropped.load() : dropped; }
double   Recording::Duration() const { return session ? std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count() : elapsed; }
bool     Recording::Export(const std::string& path, const std::vector<bool>& selected, const Frame& frame, Range window, bool overwrite) {
  if (frame.traces.size() != plot.Signals().size() || !(window.min < window.max)) {
    error = "No capture available";
    return false;
  }
  if (selected.size() != frame.traces.size()) {
    error = "Invalid signal selection";
    return false;
  }
  const auto inWindow   = [&](const Sample& sample) { return frame.triggerUs || (sample.timeUs >= window.min && sample.timeUs <= window.max); };
  bool       hasSamples = false;
  for (size_t id = 0; id < selected.size(); ++id) {
    if (selected[id] && std::any_of(frame.traces[id].begin(), frame.traces[id].end(), inWindow)) {
      hasSamples = true;
      break;
    }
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
  std::vector<double> values(frame.traces.size());
  for (size_t id = 0; id < output.batches.size(); ++id) {
    const auto& batch = output.batches[id];
    if (batch.ids.empty()) continue;
    const auto& trace = frame.traces[batch.ids.front()];
    for (size_t row = 0; row < trace.size(); ++row) {
      const auto& sample = trace[row];
      if (!inWindow(sample)) continue;
      if (output.shared) {
        for (auto channel : batch.ids) {
          const auto& other = frame.traces[channel];
          if (row >= other.size() || other[row].timeUs != sample.timeUs || other[row].gapBefore != sample.gapBefore) {
            output.failed = true;
            break;
          }
          values[channel] = other[row].value;
        }
        output.Append(id, sample.timeUs, values.data(), sample.gapBefore);
      } else output.Append(id, sample.timeUs, &sample.value, sample.gapBefore);
    }
  }
  const bool ok = output.Close();
  error         = output.error;
  return ok;
}
} // namespace RtPlot

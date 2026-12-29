#include "DaqTool.h"
#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>
DaqTool::DaqTool(size_t batches) : storage(batches + 1), display(storage) {}
float DaqTool::Physical(unsigned, const DaqChannel& ch, uint32_t bits) {
  double value;
  switch (ch.format) {
  case DaqFormat_Int16: value = int16_t(bits) / 32768.; break;
  case DaqFormat_Uint16: value = bits / 65536.; break;
  case DaqFormat_Int32: value = int32_t(bits) / 2147483648.; break;
  case DaqFormat_Uint32: value = bits / 4294967296.; break;
  case DaqFormat_Float32: value = std::bit_cast<float>(bits); break;
  default: throw std::invalid_argument("Invalid DAQ format");
  }
  return float(value * ch.scale + ch.offset);
}
void DaqTool::Configure(Convert conversion) {
  if (!registry.Ready() || configured) throw std::logic_error("DAQ registry unavailable");
  convert = conversion;
  for (size_t i = 0; i < registry.Count(); ++i) {
    const auto&                 source = registry[i];
    std::vector<RtPlot::Signal> signals;
    for (size_t j = 0; j < source.desc.channelCount; ++j) {
      const auto& ch = source.channels[j];
      signals.push_back({std::string(source.desc.name) + "/" + ch.name, ch.unit, 8192});
      streams[i].selected[j] = true;
    }
    streams[i].plot = std::make_unique<RtPlot::Plot>(std::move(signals));
  }
  configured = true;
  started    = Clock::now();
}
void DaqTool::Lost() {
  registry.Lost();
  ++errors;
  for (auto& clock : clocks) clock.gap = true;
}
void DaqTool::Receive(const uint8_t* data, size_t size) {
  ++packets;
  const auto event = registry.Receive(data, size);
  if (!size || !data || Daq::DaqGetStreamId(*data) >= registry.Count()) {
    ++errors;
    return;
  }
  const size_t id      = Daq::DaqGetStreamId(*data);
  auto&        clock   = clocks[id];
  auto&        stats   = streams[id];
  const auto&  source  = registry[id];
  const auto&  decoder = source.decoder;
  if (event == Daq::DecodeEvent::Waiting) {
    ++waiting;
    return;
  }
  if (event == Daq::DecodeEvent::Partial) return;
  if (event == Daq::DecodeEvent::Sync) {
    const uint32_t delta = decoder.NextCounter() - clock.next;
    if (clock.rate) {
      if (delta || clock.gap) {
        ++stats.discontinuities;
        clock.gap = true;
      }
      if (delta < 0x80000000u) {
        stats.missing += delta;
        clock.ticks   += delta;
      }
      if (clock.rate != decoder.Rate() || delta >= 0x80000000u) {
        clock.origin += clock.ticks / clock.rate * 1000000000LL + clock.ticks % clock.rate * 1000000000LL / clock.rate;
        clock.ticks   = 0;
      }
    }
    clock.next = decoder.NextCounter();
    stats.rate = clock.rate = decoder.Rate();
    return;
  }
  if (event != Daq::DecodeEvent::Complete) {
    ++errors;
    clock.gap = true;
    return;
  }
  Batch batch{};
  batch.stream = id;
  batch.count  = decoder.Count();
  batch.gap    = clock.gap;
  clock.gap    = false;
  clock.next   = decoder.NextCounter();
  for (size_t row = 0; row < batch.count; ++row) {
    const auto tick  = clock.ticks++;
    batch.times[row] = clock.origin + tick / clock.rate * 1000000000LL + tick % clock.rate * 1000000000LL / clock.rate;
  }
  for (size_t channel = 0; channel < source.desc.channelCount; ++channel) {
    for (size_t row = 0; row < batch.count; ++row) {
      uint32_t bits{};
      decoder.SampleBits(channel, row, bits);
      batch.values[channel][row] = convert(Daq::DaqMakeId(id, channel), source.channels[channel], bits);
    }
  }
  stats.rows += batch.count;
  {
    std::lock_guard lock(mutex);
    if (active && groups[id] != SIZE_MAX) {
      HdfUtil::Column columns[Daq::DaqMaxChannels + 3];
      size_t          count = 0;
      for (size_t j = 0; j < source.desc.channelCount; ++j)
        if (stats.selected[j]) columns[count++] = static_cast<const float*>(batch.values[j]);
      uint32_t counters[64], rates[64];
      uint8_t  gaps[64]{};
      gaps[0] = batch.gap || clock.recordingGap;
      for (size_t row = 0; row < batch.count; ++row) {
        counters[row] = decoder.FirstCounter() + row;
        rates[row]    = clock.rate;
      }
      columns[count++]   = static_cast<const uint32_t*>(counters);
      columns[count++]   = static_cast<const uint32_t*>(rates);
      columns[count++]   = static_cast<const uint8_t*>(gaps);
      auto result        = recorder.Append(groups[id], batch.times, batch.count, columns, count);
      clock.recordingGap = result == HdfUtil::Result::Full;
      if (result != HdfUtil::Result::Accepted && result != HdfUtil::Result::Full) failed = true;
    }
  }
  batch.gap        |= clock.displayGap;
  clock.displayGap  = !display.Push(batch);
  if (clock.displayGap) stats.skipped += batch.count;
}
void DaqTool::UpdatePlot() {
  Batch batch{};
  for (size_t n = 0; n < 64 && display.Pop(batch); ++n) {
    auto& stream = streams[batch.stream];
    for (size_t j = 0; j < registry[batch.stream].desc.channelCount; ++j) {
      RtPlot::Sample samples[64];
      for (size_t row = 0; row < batch.count; ++row) samples[row] = {batch.times[row] / 1000, batch.values[j][row], !row && batch.gap};
      if (!stream.plot->Push(j, samples, batch.count)) ++errors;
    }
    plotted += batch.count;
  }
  for (size_t i = 0; i < registry.Count(); ++i) streams[i].plot->Publish();
}
bool DaqTool::Start(std::string destination, size_t queueBatches, unsigned deflate) {
  if (Busy() || active || !configured || destination.empty() || !queueBatches || queueBatches > 1024) return false;
  std::vector<HdfUtil::Group> schema;
  HdfUtil::Options            options;
  options.queueBatches = queueBatches;
  options.deflate = deflate;
  for (size_t i = 0; i < registry.Count(); ++i) {
    const auto&    source = registry[i];
    HdfUtil::Group group{"stream_" + std::to_string(i), {}};
    options.metadata[group.name] = source.desc.name;
    groups[i]                    = SIZE_MAX;
    for (size_t j = 0; j < source.desc.channelCount; ++j) {
      if (!streams[i].selected[j]) continue;
      const auto& ch   = source.channels[j];
      auto        name = std::to_string(j) + "_" + ch.name;
      std::replace(name.begin(), name.end(), '/', '_');
      group.signals.push_back({name, ch.unit, static_cast<const float*>(nullptr)});
      options.metadata[group.name + "_" + std::to_string(j)] = std::string(ch.name) + " format=" + std::to_string(ch.format) +
                                                               " scale=" + std::to_string(ch.scale) + " offset=" + std::to_string(ch.offset);
    }
    if (group.signals.empty()) continue;
    group.signals.push_back({"counter", "", static_cast<const uint32_t*>(nullptr)});
    group.signals.push_back({"rate", "Hz", static_cast<const uint32_t*>(nullptr)});
    group.signals.push_back({"gap", "", static_cast<const uint8_t*>(nullptr)});
    groups[i] = schema.size();
    schema.push_back(std::move(group));
  }
  if (schema.empty()) return false;
  path = std::move(destination);
  error.clear();
  failed  = false;
  opening = true;
  task    = std::async(std::launch::async, [this, schema = std::move(schema), options = std::move(options)] { return recorder.Open(path, schema, options); });
  return true;
}
bool DaqTool::Stop() {
  if (!active || Busy()) return false;
  {
    std::lock_guard lock(mutex);
    finalStats = recorder.Stats();
    active = false;
  }
  opening = false;
  task    = std::async(std::launch::async, [this] { return recorder.Close(); });
  return true;
}
void DaqTool::UpdateRecording() {
  if (Busy() && task.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    if (!task.get()) error = recorder.Error();
    else if (opening) {
      std::lock_guard lock(mutex);
      for (auto& clock : clocks) clock.recordingGap = false;
      recordingStart = Clock::now();
      active         = true;
    }
    if (!opening) finalStats = recorder.Stats();
  }
  if (active && (failed || recorder.Stats().failed)) {
    error = "Recording writer failed";
    Stop();
  }
}
HdfUtil::Statistics DaqTool::Stats() { return active ? recorder.Stats() : finalStats; }

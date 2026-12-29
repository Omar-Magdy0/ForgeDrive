#include "DaqToolSession.h"
#include "McpArguments.h"
#include <ImGuiFileDialog.h>
#include <cstdio>
bool DaqTool::Session::Refresh() {
  if (rpc.Busy() || daq->Busy() || daq->Recording()) return false;
  acquisition.store(nullptr);
  plotting = {};
  for (auto& view : views) view = {};
  daq        = std::make_shared<DaqTool>();
  sync       = 0;
  syncFailed = false;
  return true;
}
void DaqTool::Session::Poll() {
  daq->UpdateRecording();
  if (exporting.valid() && exporting.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    try {
      exportError = exporting.get();
    } catch (const std::exception& e) { exportError = e.what(); }
  }
  auto& registry = daq->registry;
  if (!rpc.Schema() || DiscoveryFailed() || rpc.Busy()) return;
  if (registry.Ready() && !acquisition.load()) {
    daq->Configure(conversion);
    acquisition.store(daq);
    if (registry.Count()) {
      for (size_t i = 0; i < registry.Count(); ++i) {
        auto& view              = views[i];
        view.capture            = std::make_unique<RtPlot::Recording>(*daq->streams[i].plot);
        view.scope              = std::make_unique<RtPlot::Scope>(*view.capture);
        view.scope->captureOnly = true;
      }
      plotting = std::jthread([tool = daq](std::stop_token stop) {
        while (!stop.stop_requested()) {
          tool->UpdatePlot();
          std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
      });
    }
  }
  if (registry.Ready() && sync >= registry.Count()) return;
  const auto  method  = registry.Method();
  const char* name    = method == 8000 ? "Daq.GetRegistry" : method == 8001 ? "Daq.GetStream" : method == 8002 ? "Daq.GetChannel" : "Daq.StreamSync";
  const auto  matches = rpc.Search(name, true);
  if (matches.size() != 1) {
    syncFailed = true;
    return;
  }
  try {
    const auto address = method ? registry.Address() : Daq::DaqMakeId(sync, 0);
    rpc.Prepare(matches.front(), method == 8000 ? "{}" : R"({"daqId":)" + std::to_string(address) + "}");
    rpc.OnReply([this, method](const FdrpcSession::Message* result) {
      pending = 0;
      if (!result) {
        syncFailed = true;
        return;
      }
      auto bytes = result->SerializeAsString();
      if (method) daq->registry.Descriptor(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
      else if (bytes.empty()) ++sync;
      else syncFailed = true;
    });
    send();
    pending = rpc.OperationId();
  } catch (const std::exception& e) {
    syncFailed = true;
    daq->error = e.what();
  }
}
void DaqTool::Session::DrawControls(const ForgeStyle& style) {
  ImGui::PushID(this);
  if (ImGui::Button("Refresh registry")) Refresh();
  if (DiscoveryFailed()) ImGui::TextUnformatted("DAQ discovery or synchronization failed");
  if (!daq->configured || !daq->registry.Count()) {
    ImGui::TextUnformatted(daq->registry.Ready() ? "No streams" : "Discovering streams");
    ImGui::PopID();
    return;
  }
  const bool active = daq->Recording();
  const bool busy   = daq->Busy();
  ImGui::SameLine();
  if (active) {
    if (ImGui::Button("Stop recording")) daq->Stop();
  } else {
    ImGui::BeginDisabled(busy);
    if (ImGui::Button("Recording")) ImGui::OpenPopup("Recording");
    ImGui::EndDisabled();
  }
  const auto stats = daq->Stats();
  if (busy) ImGui::TextUnformatted("Updating recording");
  else if (active) ImGui::Text("%.5g s", std::chrono::duration<double>(Clock::now() - daq->recordingStart).count());
  else ImGui::TextUnformatted("Recording idle");
  ImGui::SameLine();
  ImGui::PushFont(style.fonts.IconM);
  ImGui::TextUnformatted(ICON_FA_CIRCLE_INFO);
  ImGui::PopFont();
  if (ImGui::BeginItemTooltip()) {
    ImGui::Text("Packets %llu  Errors %llu  Waiting %llu  Displayed rows %llu", (unsigned long long)daq->packets.load(), (unsigned long long)daq->errors.load(),
                (unsigned long long)daq->waiting.load(), (unsigned long long)daq->plotted.load());
    for (size_t i = 0; i < daq->registry.Count(); ++i) {
      const auto& stream = daq->streams[i];
      ImGui::Text("%s  Rows %llu  Missing samples %llu  Discontinuities %llu  Display skips %llu", daq->registry[i].desc.name,
                  (unsigned long long)stream.rows.load(), (unsigned long long)stream.missing.load(), (unsigned long long)stream.discontinuities.load(),
                  (unsigned long long)stream.skipped.load());
    }
    if (stats.capacityRows) {
      ImGui::Text("Written %s", RtPlot::FormatCount(stats.persistedRows).c_str());
      ImGui::Text("Accepted rows %llu  Written %llu  Dropped rows %llu\nQueue %llu / %zu (%.1f%%)  Peak %llu  %.0f rows/s",
                  (unsigned long long)stats.acceptedRows, (unsigned long long)stats.persistedRows, (unsigned long long)stats.droppedRows,
                  (unsigned long long)stats.queuedRows, stats.capacityRows, 100.0 * stats.queuedRows / stats.capacityRows, (unsigned long long)stats.peakRows,
                  stats.rowsPerSecond);
    }
    ImGui::EndTooltip();
  }
  const auto key    = "DAQ recording path##" + std::to_string(ImGui::GetID("path"));
  auto*      dialog = ImGuiFileDialog::Instance();
  if (ImGui::BeginPopup("Recording")) {
    ImGui::BeginDisabled(active || busy);
    ImGui::SetNextItemWidth(260);
    ImGui::InputText("##destination", destination, sizeof destination);
    ImGui::SameLine();
    if (ImGui::Button("Browse")) {
      IGFD::FileDialogConfig config;
      config.path     = ".";
      config.fileName = "data.h5";
      config.flags    = ImGuiFileDialogFlags_Modal;
      dialog->OpenDialog(key, "Select a new HDF5 file", ".h5", config);
    }
    size_t selected = 0;
    for (size_t i = 0; i < daq->registry.Count(); ++i)
      for (size_t j = 0; j < daq->registry[i].desc.channelCount; ++j) selected += daq->streams[i].selected[j];
    ImGui::SetNextItemWidth(180);
    const auto label = std::to_string(selected) + " selected";
    if (ImGui::BeginCombo("Record signals", label.c_str())) {
      for (size_t i = 0; i < daq->registry.Count(); ++i) {
        const auto& source = daq->registry[i];
        ImGui::PushID(int(i));
        ImGui::SeparatorText(source.desc.name);
        for (size_t j = 0; j < source.desc.channelCount; ++j) {
          ImGui::PushID(int(j));
          ImGui::Checkbox(source.channels[j].name, &daq->streams[i].selected[j]);
          ImGui::PopID();
        }
        ImGui::PopID();
      }
      ImGui::EndCombo();
    }
    ImGui::SetNextItemWidth(120);
    ImGui::InputInt("Buffer seconds", &bufferSeconds);
    bufferSeconds  = std::clamp(bufferSeconds, 1, 60);
    size_t maxRate = 0, width = 0, throughput = 0;
    for (size_t i = 0; i < daq->registry.Count(); ++i) {
      const auto& stream   = daq->streams[i];
      size_t      channels = 0;
      for (size_t j = 0; j < daq->registry[i].desc.channelCount; ++j) channels += stream.selected[j];
      if (!channels) continue;
      const size_t row   = 17 + 4 * channels;
      const size_t rate  = stream.rate.load();
      width             += row;
      throughput        += row * rate;
      maxRate            = std::max(maxRate, rate);
    }
    const size_t batches = std::clamp<size_t>((maxRate * bufferSeconds + 1023) / 1024, 8, 1024);
    ImGui::Text("Estimated %.2f MiB  %.2f MiB/s", (batches * 1024 + 1) * width / 1048576.0, throughput / 1048576.0);
    ImGui::BeginDisabled(!selected || !destination[0]);
    if (ImGui::Button("Start recording") && daq->Start(destination, batches)) {
      ++recordingId;
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    ImGui::EndPopup();
  }
  if (dialog->Display(key)) {
    if (dialog->IsOk() && !active && !busy) {
      const auto path = dialog->GetFilePathName();
      if (path.size() < sizeof destination) std::snprintf(destination, sizeof destination, "%s", path.c_str());
      else destination[0] = 0;
    }
    dialog->Close();
  }
  if (!daq->error.empty()) ImGui::TextWrapped("%s", daq->error.c_str());
  for (size_t i = 0; i < daq->registry.Count(); ++i) {
    auto& stream = daq->streams[i];
    auto& source = daq->registry[i];
    ImGui::PushID(int(i));
    if (ImGui::TreeNode("stream", "%s", source.desc.name)) {
      ImGui::Text("Stream %zu  %u channels  %s Hz", i, source.desc.channelCount, RtPlot::FormatCount(stream.rate.load()).c_str());
      for (size_t j = 0; j < source.desc.channelCount; ++j) {
        ImGui::PushID(int(j));
        const auto& ch = source.channels[j];
        if (ImGui::TreeNode("channel", "%s [%s]", ch.name, ch.unit)) {
          ImGui::Text("Channel %zu  Format %d  Compression %d  Packing %d", j, ch.format, ch.comp, ch.packing);
          ImGui::Text("Scale %s  Offset %s", RtPlot::FormatNumber(ch.scale).c_str(), RtPlot::FormatNumber(ch.offset).c_str());
          if (ImGui::IsItemHovered()) ImGui::SetTooltip("Scale %.17g  Offset %.17g", ch.scale, ch.offset);
          ImGui::TreePop();
        }
        ImGui::PopID();
      }
      ImGui::TreePop();
    }
    ImGui::PopID();
  }
  ImGui::PopID();
}
void DaqTool::Session::DrawPlots(size_t stream) {
  if (stream < StreamCount()) Scope(stream).Draw();
}
namespace {
struct DaqInput {
  std::string action, id, path;
  Json        signals;
  double      level, hysteresis;
  unsigned    edge, holdoffUs, recordingId, deflate;
  unsigned    stream, channel, limit, offset, batches, enabled, decimation, mode, preUs, postUs;
};
} // namespace
Json DaqTool::Session::Call(const Json& args) {
  auto&      data   = *daq;
  const auto action = String(args, "action");
  if (action == "refresh") {
    Fields(args, {"id"});
    if (!Refresh()) throw std::runtime_error("RPC or recording busy");
    return Status("daq", "discovering");
  }
  if (action == "status") {
    Fields(args, {"id"});
    auto stats = data.Stats();
    Json result;
    result["discovery"]         = DiscoveryFailed() ? "failed" : data.configured && sync >= data.registry.Count() ? "ready" : "pending";
    result["exporting"]         = exporting.valid();
    result["exportError"]       = exportError;
    result["recordingId"]       = recordingId;
    result["packets"]           = data.packets.load();
    result["errors"]            = data.errors.load();
    result["waiting"]           = data.waiting.load();
    result["plotted"]           = data.plotted.load();
    result["recording"]         = data.Recording();
    result["busy"]              = data.Busy();
    result["path"]              = data.path;
    result["error"]             = data.error;
    result["elapsed"]           = data.Recording() ? std::chrono::duration<double>(DaqTool::Clock::now() - data.recordingStart).count() : 0.;
    result["written"]           = stats.persistedRows;
    result["accepted"]          = stats.acceptedRows;
    result["dropped"]           = stats.droppedRows;
    result["queued"]            = stats.queuedRows;
    result["peak"]              = stats.peakRows;
    result["capacityPerStream"] = stats.capacityRowsPerGroup;
    return result;
  }
  if (!data.configured || !data.registry.Count()) throw std::runtime_error("DAQ unavailable");
  if (action == "signals") {
    Fields(args, {"id", "offset", "limit"});
    Json::array_t items;
    for (size_t i = 0; i < data.registry.Count(); ++i) {
      auto&       stream = data.streams[i];
      const auto& source = data.registry[i];
      for (size_t j = 0; j < source.desc.channelCount; ++j) {
        const auto& ch = source.channels[j];
        Json        item;
        item["stream"]          = i;
        item["name"]            = std::string(source.desc.name);
        item["channel"]         = j;
        item["signal"]          = std::string(ch.name);
        item["unit"]            = std::string(ch.unit);
        item["format"]          = int(ch.format);
        item["compression"]     = int(ch.comp);
        item["packing"]         = int(ch.packing);
        item["scale"]           = ch.scale;
        item["offset"]          = ch.offset;
        const auto& settings    = Scope(i).Trigger();
        item["mode"]            = int(settings.mode);
        item["source"]          = settings.source;
        item["decimation"]      = settings.decimation;
        item["visible"]         = Scope(i).GetChannel(j).visible;
        item["selected"]        = stream.selected[j];
        item["hz"]              = stream.rate.load();
        item["rows"]            = stream.rows.load();
        const auto seconds      = std::chrono::duration<double>(DaqTool::Clock::now() - data.started).count();
        item["rowsPerSecond"]   = seconds > 0 ? stream.rows.load() / seconds : 0.;
        item["missing"]         = stream.missing.load();
        item["discontinuities"] = stream.discontinuities.load();
        item["displaySkipped"]  = stream.skipped.load();
        items.push_back(std::move(item));
      }
    }
    return Page(args, items);
  }
  if (action == "start") {
    Fields(args, {"id", "path", "batches", "signals", "deflate"});
    if (data.Busy() || data.Recording()) throw std::runtime_error("Recording busy");
    auto path = String(args, "path");
    if (path.contains('\0')) throw std::invalid_argument("Invalid path");
    auto batches = Number(args, "batches", 8, 1024);
    if (args.contains("signals")) {
      if (!args["signals"].is_array() || args["signals"].get_array().empty()) throw std::invalid_argument("Expected signal list");
      bool selection[Daq::DaqMaxStreams][Daq::DaqMaxChannels]{};
      for (const auto& signal : args["signals"].get_array()) {
        if (!signal.is_object()) throw std::invalid_argument("Expected signal object");
        Fields(signal, {"stream", "channel"});
        auto i = Number(signal, "stream", UINT64_MAX, data.registry.Count() - 1);
        if (i == UINT64_MAX) throw std::invalid_argument("Expected stream");
        auto j = Number(signal, "channel", UINT64_MAX, data.registry[i].desc.channelCount - 1);
        if (j == UINT64_MAX) throw std::invalid_argument("Expected channel");
        selection[i][j] = true;
      }
      for (size_t i = 0; i < data.registry.Count(); ++i) std::ranges::copy(selection[i], data.streams[i].selected);
    }
    if (!data.Start(path, batches, Number(args, "deflate", 0, 9))) throw std::runtime_error("Cannot start recording");
    auto result           = Status("daq", "opening");
    result["recordingId"] = ++recordingId;
    return result;
  }
  if (action == "stop") {
    Fields(args, {"id", "recordingId"});
    if (Number(args, "recordingId", recordingId, UINT64_MAX) != recordingId) throw std::runtime_error("Recording replaced");
    if (!data.Stop()) throw std::runtime_error("Recording inactive or busy");
    return Status("daq", "closing");
  }
  const auto i = Number(args, "stream", UINT64_MAX, data.registry.Count() - 1);
  if (i == UINT64_MAX) throw std::invalid_argument("Expected stream");
  auto& stream = data.streams[i];
  auto& scope  = Scope(i);
  if (action == "layout/save" || action == "layout/load") {
    Fields(args, {"id", "stream", "path"});
    const auto path = String(args, "path");
    if (path.find('\0') != std::string::npos) throw std::invalid_argument("Invalid layout path");
    const bool save = action == "layout/save";
    if (!(save ? scope.SaveLayout(path) : scope.LoadLayout(path))) throw std::runtime_error(scope.LayoutError());
    return Status(path, save ? "saved" : "loaded");
  }
  if (action == "export") {
    Fields(args, {"id", "stream", "path"});
    auto              path = String(args, "path");
    std::vector<bool> selected(stream.selected, stream.selected + data.registry[i].desc.channelCount);
    if (path.contains('\0') || exporting.valid()) throw std::runtime_error("Invalid path or export busy");
    exportError.clear();
    exporting = std::async(std::launch::async, [owner = daq, i, path, selected = std::move(selected)] {
      auto&         plot = *owner->streams[i].plot;
      RtPlot::Frame frame;
      if (!plot.Snapshot(frame)) return std::string("No capture available");
      RtPlot::Recording capture(plot);
      if (!capture.Export(path, selected, frame, {double(frame.beginUs), double(frame.endUs) + 1})) return capture.Error();
      return std::string{};
    });
    return Status(path, "exporting");
  }
  if (action == "capture") {
    Fields(args, {"id", "stream"});
    return Status("daq", stream.plot->CaptureStatus());
  }
  const auto j = Number(args, "channel", UINT64_MAX, data.registry[i].desc.channelCount - 1);
  if (j == UINT64_MAX) throw std::invalid_argument("Expected channel");
  if (action == "select") {
    Fields(args, {"id", "stream", "channel", "enabled"});
    if (data.Busy() || data.Recording()) throw std::runtime_error("Recording selection locked");
    stream.selected[j] = Number(args, "enabled", 1, 1);
    return Status("daq", "configured");
  }
  if (action == "configure") {
    Fields(args, {"id", "stream", "channel", "decimation", "enabled", "mode", "preUs", "postUs", "edge", "level", "hysteresis", "holdoffUs"});
    auto settings       = scope.Trigger();
    settings.source     = j;
    settings.mode       = RtPlot::Mode(Number(args, "mode", unsigned(settings.mode), 3));
    settings.preUs      = Number(args, "preUs", settings.preUs, 60000000);
    settings.postUs     = Number(args, "postUs", settings.postUs, 60000000);
    settings.decimation = Number(args, "decimation", settings.decimation, 100000);
    if (!settings.decimation) throw std::invalid_argument("Expected positive decimation");
    settings.edge      = RtPlot::Edge(Number(args, "edge", unsigned(settings.edge), 1));
    settings.holdoffUs = Number(args, "holdoffUs", settings.holdoffUs, 60000000);
    auto real = [&](const char* key, double fallback) {
      if (!args.contains(key)) return fallback;
      const auto& value = args[key];
      if (!value.is_number()) throw std::invalid_argument("Expected numeric trigger setting");
      if (value.is_uint64()) return double(value.get<uint64_t>());
      if (value.is_int64()) return double(value.get<int64_t>());
      return value.get<double>();
    };
    settings.level = real("level", settings.level);
    settings.hysteresis = real("hysteresis", settings.hysteresis);
    auto channel    = scope.GetChannel(j);
    channel.visible = Number(args, "enabled", channel.visible, 1);
    scope.SetTrigger(settings);
    scope.SetChannel(j, channel);
    return Status("daq", "configured");
  }
  if (action == "recent") {
    Fields(args, {"id", "stream", "channel", "limit"});
    const auto                  limit = Number(args, "limit", 16, 128);
    std::vector<RtPlot::Sample> samples;
    stream.plot->Read(j, 0, INT64_MAX, samples);
    Json::array_t items;
    for (size_t n = samples.size() - std::min<size_t>(limit, samples.size()); n < samples.size(); ++n) {
      Json item;
      item["us"]    = samples[n].timeUs;
      item["value"] = samples[n].value;
      item["gap"]   = samples[n].gapBefore;
      items.push_back(std::move(item));
    }
    return Json(std::move(items));
  }
  throw std::invalid_argument("Unknown DAQ action");
}
void DaqTool::Session::Register(Mcp& mcp, std::function<Session*(const std::string&)> find) {
  mcp.Register<DaqInput>("daq",
                         "id=connection. status, refresh, signals [offset,limit], select stream channel enabled (0/1), start path [batches], stop, recent "
                         "stream channel [limit], configure stream channel [decimation,enabled], export, layout/save and layout/load each take stream path.",
                         [find = std::move(find)](const Json& args) {
                           auto* tool = find(String(args, "id"));
                           if (!tool) throw std::invalid_argument("Start a device window first");
                           return tool->Call(args);
                         },
                         {"status", "refresh", "signals", "select", "start", "stop", "recent", "capture", "export", "configure", "layout/save", "layout/load"});
}

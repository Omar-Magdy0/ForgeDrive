#include "Fdmc.h"
#include "McpArguments.h"
#include <ranges>
namespace {
struct RpcInput {
  std::string action, id, name;
  Json        args;
  unsigned    limit, offset;
};
Json Describe(const FdrpcTool::Method* method) {
  Json result;
  result["name"]    = method->full_name();
  result["returns"] = method->output_type()->full_name();
  result["args"]    = Json::object_t{};
  auto* input       = method->input_type();
  for (int i = 0; i < input->field_count(); ++i) {
    auto*       field = input->field(i);
    std::string type  = field->type_name();
    if (field->is_repeated()) type += "[]";
    if (field->is_required()) type += " required";
    if (field->enum_type()) {
      type.clear();
      for (int j = 0; j < field->enum_type()->value_count(); ++j) {
        if (j) type += "|";
        type += field->enum_type()->value(j)->name();
      }
    }
    result["args"][field->name()] = type;
  }
  return result;
}
Json RpcCall(LaunchFdmc& tool, const Json& args) {
  auto& rpc    = tool.RpcTool();
  auto  action = String(args, "action");
  auto  name   = String(args, "name");
  if (action == "search") {
    Fields(args, {"id", "name", "limit", "offset"});
    Json::array_t items;
    for (auto* method : rpc.Search(name)) items.emplace_back(method->full_name());
    if (items.empty()) throw std::invalid_argument("No RPC " + name + ". Try a shorter substring");
    return Page(args, items);
  }
  if (action != "invoke" && action != "select" && action != "describe") throw std::invalid_argument("Expected search, describe, select or invoke");
  if (action == "invoke") Fields(args, {"id", "name", "args"});
  else Fields(args, {"id", "name"});
  auto matches = rpc.Search(name, true);
  if (matches.empty()) throw std::invalid_argument("No RPC " + name + ". Use search");
  if (matches.size() > 1) {
    std::string error = "Ambiguous RPC. Use ";
    for (auto* method : matches | std::views::take(4)) error += method->full_name() + " ";
    throw std::invalid_argument(error);
  }
  auto* method = matches.front();
  if (action == "describe") return Describe(method);
  if (action == "select") {
    if (rpc.Busy()) throw std::runtime_error("Conflict: RPC in flight");
    rpc.Select(method);
    return Status(method->full_name(), "selected");
  }
  if (!args.contains("args") || !args["args"].is_object()) throw std::invalid_argument("Expected args object. Use describe");
  rpc.Prepare(method, glz::write_json(args["args"]).value());
  tool.Send(true);
  Json result;
  result["operation"] = rpc.OperationId();
  result["status"]    = "pending";
  return result;
}
} // namespace
namespace {
struct DaqInput {
  std::string action, id, path;
  unsigned    stream, channel, limit, offset, batches, enabled, decimation, mode, preUs, postUs;
};
Json DaqCall(LaunchFdmc& tool, const Json& args) {
  auto&      daq    = tool.Daq();
  const auto action = String(args, "action");
  if (action == "refresh") {
    Fields(args, {"id"});
    if (!tool.Refresh()) throw std::runtime_error("RPC or recording busy");
    return Status("daq", "discovering");
  }
  if (action == "status") {
    Fields(args, {"id"});
    auto stats = daq.Stats();
    Json result;
    result["discovery"]         = tool.DiscoveryFailed() ? "failed" : daq.registry.Ready() ? "ready" : "pending";
    result["packets"]           = daq.packets.load();
    result["errors"]            = daq.errors.load();
    result["waiting"]           = daq.waiting.load();
    result["plotted"]           = daq.plotted.load();
    result["recording"]         = daq.Recording();
    result["busy"]              = daq.Busy();
    result["path"]              = daq.path;
    result["error"]             = daq.error;
    result["elapsed"]           = daq.Recording() ? std::chrono::duration<double>(DaqTool::Clock::now() - daq.recordingStart).count() : 0.;
    result["written"]           = stats.persistedRows;
    result["accepted"]          = stats.acceptedRows;
    result["dropped"]           = stats.droppedRows;
    result["queued"]            = stats.queuedRows;
    result["peak"]              = stats.peakRows;
    result["capacityPerStream"] = stats.capacityRowsPerGroup;
    return result;
  }
  if (!daq.configured || !daq.registry.Count()) throw std::runtime_error("DAQ unavailable");
  if (action == "signals") {
    Fields(args, {"id", "offset", "limit"});
    Json::array_t items;
    for (size_t i = 0; i < daq.registry.Count(); ++i) {
      auto&       stream = daq.streams[i];
      const auto& source = daq.registry[i];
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
        const auto& settings    = tool.Scope(i).Trigger();
        item["mode"]            = int(settings.mode);
        item["source"]          = settings.source;
        item["decimation"]      = settings.decimation;
        item["visible"]         = tool.Scope(i).GetChannel(j).visible;
        item["selected"]        = stream.selected[j];
        item["hz"]              = stream.rate.load();
        item["rows"]            = stream.rows.load();
        const auto seconds      = std::chrono::duration<double>(DaqTool::Clock::now() - daq.started).count();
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
    Fields(args, {"id", "path", "batches"});
    if (!daq.Start(String(args, "path"), Number(args, "batches", 8, 1024))) throw std::runtime_error("Cannot start recording");
    return Status("daq", "opening");
  }
  if (action == "stop") {
    Fields(args, {"id"});
    if (!daq.Stop()) throw std::runtime_error("Recording inactive or busy");
    return Status("daq", "closing");
  }
  const auto i = Number(args, "stream", UINT64_MAX, daq.registry.Count() - 1);
  if (i == UINT64_MAX) throw std::invalid_argument("Expected stream");
  auto& stream = daq.streams[i];
  auto& scope  = tool.Scope(i);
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
    std::vector<bool> selected(stream.selected, stream.selected + daq.registry[i].desc.channelCount);
    RtPlot::Frame     frame;
    if (!scope.Running() || (!stream.plot->TryTake(frame) && !stream.plot->Update(frame))) frame = scope.Snapshot();
    if (frame.traces.empty()) throw std::runtime_error("No capture available");
    RtPlot::Recording capture(*stream.plot);
    if (!capture.Export(path, selected, frame, {double(frame.beginUs), double(frame.endUs) + 1})) throw std::runtime_error(capture.Error());
    return Status(path, "exported");
  }
  const auto j = Number(args, "channel", UINT64_MAX, daq.registry[i].desc.channelCount - 1);
  if (j == UINT64_MAX) throw std::invalid_argument("Expected channel");
  if (action == "select") {
    Fields(args, {"id", "stream", "channel", "enabled"});
    if (daq.Busy() || daq.Recording()) throw std::runtime_error("Recording selection locked");
    stream.selected[j] = Number(args, "enabled", 1, 1);
    return Status("daq", "configured");
  }
  if (action == "configure") {
    Fields(args, {"id", "stream", "channel", "decimation", "enabled", "mode", "preUs", "postUs"});
    auto settings       = scope.Trigger();
    settings.source     = j;
    settings.mode       = RtPlot::Mode(Number(args, "mode", unsigned(settings.mode), 3));
    settings.preUs      = Number(args, "preUs", settings.preUs, 60000000);
    settings.postUs     = Number(args, "postUs", settings.postUs, 60000000);
    settings.decimation = Number(args, "decimation", settings.decimation, 100000);
    if (!settings.decimation) throw std::invalid_argument("Expected positive decimation");
    auto channel    = scope.GetChannel(j);
    channel.visible = Number(args, "enabled", channel.visible, 1);
    scope.SetChannel(j, channel);
    scope.SetTrigger(settings);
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
} // namespace
void ForgeTool::RegisterRpc(Mcp& mcp) {
  mcp.Register<DaqInput>("daq",
                         "id=connection. status, refresh, signals [offset,limit], select stream channel enabled (0/1), start path [batches], stop, recent "
                         "stream channel [limit], configure stream channel [decimation,enabled], export, layout/save and layout/load each take stream path.",
                         [this](const Json& args) {
                           auto* tool = FindTool(String(args, "id"));
                           if (!tool) throw std::invalid_argument("Start a device window first");
                           return DaqCall(*tool, args);
                         },
                         {"status", "refresh", "signals", "select", "start", "stop", "recent", "export", "configure", "layout/save", "layout/load"});
  mcp.Register<
      RpcInput>("rpc",
                "id=connection, name=method. search substring [limit,offset], describe/select exact, invoke exact with args object. Read history by operation.",
                [this](const Json& args) {
                  auto* tool = FindTool(String(args, "id"));
                  if (!tool) throw std::invalid_argument("Start FdRpc with launch first");
                  return RpcCall(*tool, args);
                });
}

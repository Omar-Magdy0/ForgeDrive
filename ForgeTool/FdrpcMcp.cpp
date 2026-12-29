#include "Fdmc.h"
#include "McpArguments.h"
#include <ranges>
namespace {
struct RpcInput {
  std::string action, id, name;
  Json        args, changes;
  std::string path;
  unsigned    limit, offset;
};
Json Describe(const FdrpcTool::Method* method) {
  Json result;
  result["name"]    = method->full_name();
  result["returns"] = method->output_type()->full_name();
  for (auto* input : {method->input_type(), method->output_type()}) {
    auto& fields = result[input == method->input_type() ? "args" : "response"];
    fields       = Json::object_t{};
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
      fields[field->name()] = type;
    }
  }
  return result;
}
Json RpcCall(FdrpcConnection& connection, FdrpcTool& rpc, const Json& args) {
  auto action = String(args, "action");
  auto name   = String(args, "name");
  if (action == "search") {
    Fields(args, {"id", "name", "limit", "offset"});
    Json::array_t items;
    for (auto* method : rpc.Search(name)) items.emplace_back(method->full_name());
    if (items.empty()) throw std::invalid_argument("No RPC " + name + ". Try a shorter substring");
    return Page(args, items);
  }
  if (action != "rmw" && action != "invoke" && action != "select" && action != "describe")
    throw std::invalid_argument("Expected search, describe, select or invoke");
  if (action == "rmw") Fields(args, {"id", "name", "args", "changes"});
  else if (action == "invoke") Fields(args, {"id", "name", "args"});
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
  if (action == "rmw") {
    if (!args.contains("changes") || !args["changes"].is_object() || args["changes"].get_object().empty())
      throw std::invalid_argument("Expected nonempty changes");
    connection.rpc.PrepareUpdate(method, glz::write_json(args["args"]).value(), glz::write_json(args["changes"]).value(),
                                 [&connection](std::string error) { connection.updateResult = std::move(error); });
  } else rpc.Prepare(method, glz::write_json(args["args"]).value());
  connection.Send(true);
  Json result;
  result["operation"] = rpc.OperationId();
  result["status"]    = "pending";
  return result;
}
} // namespace
void ForgeTool::RegisterRpc(Mcp& mcp) {
  DaqTool::Session::Register(mcp, [this](const std::string& id) {
    auto* tool = FindTool(id);
    return tool ? &tool->Daq() : nullptr;
  });
  mcp.Register<RpcInput>("rpc",
                         "id=connection, name=method. search substring [limit,offset], describe/select exact, invoke exact with args object. rmw setter with "
                         "args and changes, load path. Read history by operation.",
                         [this](const Json& args) {
                           const auto id = String(args, "id");
                           for (auto& [comm, device] : devices)
                             if (device.resource == id) {
                               auto& session = *device.connection;
                               if (String(args, "action") == "load") {
                                 Fields(args, {"id", "path"});
                                 auto path = String(args, "path");
                                 if (path.contains('\0')) throw std::invalid_argument("Invalid schema path");
                                 LoadSchema(comm, path);
                                 return Status(id, "loading");
                               }
                               auto result = RpcCall(session, *device.inspector, args);
                               if (String(args, "action") == "rmw") {
                                 session.updateOperation = operations.Begin("RPCTool", "rmw", id);
                                 result["operation"]     = session.updateOperation;
                               }
                               return result;
                             }
                           throw std::invalid_argument("Unknown connection");
                         });
}

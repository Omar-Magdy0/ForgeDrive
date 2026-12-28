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
Json RpcCall(FdrpcConnection& connection, FdrpcTool& rpc, const Json& args) {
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
  mcp.Register<
      RpcInput>("rpc",
                "id=connection, name=method. search substring [limit,offset], describe/select exact, invoke exact with args object. Read history by operation.",
                [this](const Json& args) {
                  const auto id = String(args, "id");
                  for (auto& [comm, device] : devices)
                    if (device.resource == id) return RpcCall(*device.connection, *device.inspector, args);
                  throw std::invalid_argument("Unknown connection");
                });
}

#include "Fdmc.h"
#include "McpArguments.h"
struct LaunchInput {
  std::string action, id;
  unsigned    limit, offset;
};
struct StateInput {
  std::string action;
};
LaunchFdmc* ForgeTool::FindTool(const std::string& id) {
  for (auto& [resource, connection] : connectionPage.Connections())
    if (resource == id)
      for (auto& tool : launchables)
        if (auto* fdmc = dynamic_cast<LaunchFdmc*>(tool.get()); fdmc && !tool->ShouldClose() && fdmc->Connection() == connection) return fdmc;
  return nullptr;
}
void ForgeTool::RegisterLaunch(Mcp& mcp) {
  mcp.Register<LaunchInput>("launch", "list FdRpc windows or start/stop by connection id.", [this](const Json& args) {
    auto action = String(args, "action");
    if (action == "list") {
      Fields(args, {"limit", "offset"});
      Json::array_t items;
      for (auto& [id, connection] : connectionPage.Connections())
        if (FindTool(id)) items.emplace_back(id);
      return Page(args, items);
    }
    Fields(args, {"id"});
    auto id = String(args, "id");
    if (action == "start") {
      for (auto& [resource, connection] : connectionPage.Connections())
        if (resource == id) {
          Start(connection);
          return Status(id, "running");
        }
      throw std::invalid_argument("Unknown connection. Use comm list");
    }
    if (action != "stop") throw std::invalid_argument("Expected list, start or stop");
    auto* tool = FindTool(id);
    if (!tool) throw std::invalid_argument("No FdRpc window. Use launch list");
    Stop(*tool);
    return Status(id, "closing");
  });
}
void ForgeTool::RegisterState(Mcp& mcp) {
  mcp.Register<StateInput>("state",
                           "summary: page, focus, connection count and RPC state. gui: page, status and open windows. comm: interfaces and active IDs.",
                           [this](const Json& args) {
                             Fields(args, {});
                             auto action = String(args, "action");
                             Json result;
                             if (action == "comm") {
                               result["interfaces"]  = Json::array_t{"usb", "tcp"};
                               result["connections"] = Json::array_t{};
                               for (auto& [id, connection] : connectionPage.Connections()) result["connections"].get_array().emplace_back(id);
                               result["usbDiscovered"] = Usbxch::GetDiscoveredDevices().size();
                               return result;
                             }
                             if (action != "summary" && action != "gui") throw std::invalid_argument("Expected summary, gui or comm");
                             result["page"] = PageName(cState.currentPage);
                             if (mainFocused) result["focused"] = "ForgeDrive";
                             if (action == "gui") {
                               if (cState.currentPage == MainPage::Connections)
                                 result["tab"] = connectionPage.typeName[static_cast<unsigned>(connectionPage.type)];
                               if (!cState.statusTxt.empty()) result["status"] = cState.statusTxt;
                               result["windows"] = Json::array_t{};
                               for (auto& tool : launchables) {
                                 if (tool->ShouldClose()) continue;
                                 Json item;
                                 item["id"]      = tool->Resource();
                                 item["title"]   = tool->Title();
                                 item["visible"] = tool->Visible();
                                 if (tool->Focused()) result["focused"] = tool->Title();
                                 result["windows"].get_array().push_back(std::move(item));
                               }
                               return result;
                             }
                             auto connections      = connectionPage.Connections();
                             result["connections"] = connections.size();
                             for (auto& [id, connection] : connections) {
                               auto* tool   = FindTool(id);
                               auto* device = FindDevice(connection);
                               if (!device) continue;
                               if (tool && tool->Focused()) result["focused"] = tool->Title();
                               auto& rpc  = *device->inspector;
                               auto& item = result["rpc"][id];
                               if (auto* selected = rpc.Selected()) item["selected"] = selected->full_name();
                               item["session"]        = device->session;
                               item["busy"]           = rpc.Busy();
                               const auto& stats      = device->connection->bandwidth;
                               item["rx"]             = stats.rx;
                               item["tx"]             = stats.tx;
                               item["rxRate"]         = stats.rxRate;
                               item["txRate"]         = stats.txRate;
                               item["resolved"]       = device->connection->resolved;
                               item["loading"]        = device->connection->loading.valid();
                               item["identification"] = device->connection->identification;
                               item["resolution"]     = device->connection->resolution;
                               item["product"]        = device->connection->product;
                               item["fingerprint"]    = device->connection->fingerprint;
                             }
                             return result;
                           },
                           {"summary", "gui", "comm"});
}

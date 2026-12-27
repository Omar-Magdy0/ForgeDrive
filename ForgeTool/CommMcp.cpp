#include "ForgeTool.h"
#include "McpArguments.h"
#include <format>
namespace {
struct CommInput {
  std::string action, id, address;
  unsigned    port, limit, offset;
};
} // namespace
void ConnectionPage::Register(Mcp& mcp) {
  mcp.Register<
      CommInput>("comm",
                 "list active IDs or usb/discover [limit,offset]. usb/connect by id, tcp/connect by address+port. usb/disconnect or tcp/disconnect by id.",
                 [this](const Json& args) {
                   auto action = String(args, "action");
                   if (action == "list" || action == "usb/discover") {
                     Fields(args, {"limit", "offset"});
                     Json::array_t items;
                     if (action == "usb/discover") {
                       for (auto& device : Scan()) {
                         Json item;
                         item["id"]      = UsbId(device);
                         item["product"] = device.product.substr(0, 96);
                         items.push_back(item);
                       }
                       std::ranges::sort(items, {}, [](auto& item) { return item["id"].get_string(); });
                     } else {
                       for (auto& [id, connection] : Connections()) items.emplace_back(id);
                     }
                     return Page(args, items);
                   }
                   if (action == "tcp/connect") {
                     Fields(args, {"address", "port"});
                     auto address = String(args, "address");
                     auto port    = Number(args, "port", 0, 65535);
                     if (!port) throw std::invalid_argument("port required (1-65535)");
                     auto error = Connect(address, port);
                     if (!error.empty()) throw std::runtime_error("TCP: " + error);
                     return Status(std::format("tcp:{}:{}", address, port), "connected");
                   }
                   if (action != "usb/connect" && action != "usb/disconnect" && action != "tcp/disconnect")
                     throw std::invalid_argument("Expected list, usb/discover, usb/connect, usb/disconnect, tcp/connect or tcp/disconnect");
                   Fields(args, {"id"});
                   auto id = String(args, "id");
                   if (!id.starts_with(action.starts_with("usb/") ? "usb:" : "tcp:"))
                     throw std::invalid_argument("Connection id does not match interface. Use comm list");
                   if (action == "usb/connect") {
                     for (auto& device : Scan()) {
                       if (UsbId(device) != id) continue;
                       auto error = Connect(device);
                       if (!error.empty()) throw std::runtime_error("USB: " + error);
                       return Status(id, "connected");
                     }
                     throw std::invalid_argument("USB unavailable. Use usb/discover");
                   }
                   for (auto& [resource, connection] : Connections()) {
                     if (resource != id) continue;
                     Disconnect(connection);
                     return Status(id, "disconnecting");
                   }
                   throw std::invalid_argument("Unknown connection. Use list");
                 },
                 {"list", "usb/discover", "usb/connect", "usb/disconnect", "tcp/connect", "tcp/disconnect"});
}

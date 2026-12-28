#include "Fdmc.h"
#include "ForgeTool.h"
#include <format>
std::string                                 ConnectionPage::UsbId(const UsbDeviceInfo& info) { return std::format("usb:{}:{}", info.bus, info.address); }
std::vector<std::pair<std::string, IComm*>> ConnectionPage::Connections() const {
  std::vector<std::pair<std::string, IComm*>> result;
  for (auto& [device, info] : Usbxch::Snapshot()) result.emplace_back(UsbId(info), device);
  for (auto& client : TcpClient::GetConnections()) {
    std::string host;
    uint16_t    port;
    client->getAddress(host, port);
    result.emplace_back(std::format("tcp:{}:{}", host, port), client.get());
  }
  std::ranges::sort(result, {}, &std::pair<std::string, IComm*>::first);
  return result;
}
const std::vector<UsbDeviceInfo>& ConnectionPage::Scan() {
  auto        id      = fg.operations.Begin("Comm", "scan", "usb");
  const auto& devices = Usbxch::Scan();
  fg.operations.Finish(id, "ok", std::to_string(devices.size()));
  return devices;
}
std::string ConnectionPage::Connect(const UsbDeviceInfo& info) {
  auto        id = fg.operations.Begin("Comm", "connect", UsbId(info));
  std::string error;
  if (Usbxch::FindConnection(info)) error = "Already connected";
  else Usbxch::Connect(info, error);
  fg.operations.Finish(id, error.empty() ? "ok" : "transport", error);
  return error;
}
std::string ConnectionPage::Connect(std::string address, int port) {
  auto        id = fg.operations.Begin("Comm", "connect", std::format("tcp:{}:{}", address, port));
  std::string error;
  if (address.empty() || address.size() > 63 || address.contains('\0') || port < 1 || port > 65535) error = "Invalid address or port";
  else TcpClient::Connect(address, port, error);
  fg.operations.Finish(id, error.empty() ? "ok" : "transport", error);
  return error;
}
void ConnectionPage::Disconnect(IComm* comm) {
  for (auto& [resource, connection] : Connections())
    if (connection == comm) {
      auto id = fg.operations.Begin("Comm", "disconnect", resource);
      if (resource.starts_with("usb:")) Usbxch::Disconnect(static_cast<Usbxch*>(comm));
      else TcpClient::Disconnect(static_cast<TcpClient*>(comm)->shared_from_this());
      fg.operations.Finish(id, "ok");
      return;
    }
}
LaunchFdmc& ForgeTool::Start(IComm* comm) {
  for (auto& tool : launchables)
    if (auto* fdmc = dynamic_cast<LaunchFdmc*>(tool.get()); fdmc && fdmc->Connection() == comm && !tool->ShouldClose()) return *fdmc;
  for (auto& [resource, connection] : connectionPage.Connections())
    if (connection == comm) {
      auto  id   = operations.Begin("Launch", "start", resource);
      auto session=std::make_unique<FdrpcConnection>(&operations);
      if(!session->Attach(comm)){
        operations.Finish(id, "transport", "Disconnected");
        throw std::runtime_error("Disconnected");
      }
      session->rpc.AttachWhenReady(fdmcSchema);
      auto& tool=Launch<LaunchFdmc>(resource,std::move(session));
      operations.Finish(id, "ok");
      SetStatus(Style().colors.Info, "Launch " + resource);
      return tool;
    }
  throw std::runtime_error("Connection unavailable");
}
void ForgeTool::Stop(LaunchFdmc& tool) { tool.Close(); }

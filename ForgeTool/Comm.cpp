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
      if (auto* tool = fg.FindTool(resource)) tool->Close();
      auto id = fg.operations.Begin("Comm", "disconnect", resource);
      if (resource.starts_with("usb:")) Usbxch::Disconnect(static_cast<Usbxch*>(comm));
      else TcpClient::Disconnect(static_cast<TcpClient*>(comm)->shared_from_this());
      fg.operations.Finish(id, "ok");
      return;
    }
}
ForgeTool::Device* ForgeTool::FindDevice(IComm* comm) {
  auto it = devices.find(comm);
  return it == devices.end() ? nullptr : &it->second;
}
void ForgeTool::LoadSchema(IComm* comm, std::string path) {
  auto& device  = devices.at(comm);
  auto& session = *device.connection;
  if (session.rpc.Busy() || session.loading.valid() || FindTool(device.resource))
    throw std::runtime_error("Close the dashboard and finish pending requests first");
  session.resolved   = false;
  session.automatic  = false;
  session.resolution = "Loading schema";
  auto task          = std::make_shared<std::packaged_task<FdrpcRegistry::Handle()>>([this, path = std::move(path)] { return schemas.Load(path); });
  session.loading    = task->get_future().share();
  Exec([task] { (*task)(); });
}
void ForgeTool::PollDevices() {
  for (auto it = devices.begin(); it != devices.end();) {
    auto& device  = it->second;
    auto& session = *device.connection;
    if (!session.Poll()) {
      for (auto& tool : launchables)
        if (tool->Resource() == device.resource) tool->Close();
      it = devices.erase(it);
      continue;
    }
    ++it;
    if (session.loading.valid() && !session.rpc.Busy() && session.loading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
      auto ready = std::move(session.loading);
      try {
        auto schema = ready.get();
        if (!session.bootstrap && session.automatic) {
          session.bootstrap = schema;
          session.rpc.Attach(schema);
          session.Identify();
        } else {
          session.rpc.Attach(schema);
          session.resolved   = true;
          session.resolution = session.automatic ? "Resolved" : "Manual schema";
          if (session.automatic) {
            if (session.product != "Fdmc") session.resolution += " - unknown product";
            else if (!session.Compatible()) session.resolution += " - incompatible contract";
            session.automatic = false;
          }
        }
      } catch (const std::exception& e) {
        (session.identification == "Loading FdDev" ? session.identification : session.resolution) = e.what();
        session.automatic                                                                         = false;
      }
    }
    if (session.info && session.automatic && session.resolution.empty()) {
      session.resolution = "Resolving fingerprint";
      auto task          = std::make_shared<std::packaged_task<FdrpcRegistry::Handle()>>([this, product = session.product, fingerprint = session.fingerprint] {
        return schemas.ResolveDevice(product, fingerprint);
      });
      session.loading    = task->get_future().share();
      Exec([task] { (*task)(); });
    }
  }
  for (auto& [resource, comm] : connectionPage.Connections()) {
    if (devices.contains(comm)) continue;
    auto connection = std::make_shared<FdrpcConnection>(&operations);
    if (!connection->Attach(comm)) continue;
    connection->Start();
    connection->automatic = true;
    connection->loading   = bootstrap;
    devices.emplace(comm, Device{connection, std::make_shared<FdrpcTool>(*this, connection->rpc), resource, ++nextSession});
  }
}
LaunchFdmc& ForgeTool::Start(IComm* comm) {
  auto* device = FindDevice(comm);
  if (!device || !device->connection->Connection()) throw std::runtime_error("Connection unavailable");
  if (auto* tool = FindTool(device->resource)) return *tool;
  auto& session = *device->connection;
  if (session.loading.valid() || session.rpc.Busy() || (session.automatic && !session.resolved)) throw std::runtime_error("Device busy");
  if (!session.resolved) {
    if (fdmcSchema.wait_for(std::chrono::seconds(0)) != std::future_status::ready) throw std::runtime_error("Loading ForgeDriveMC schema");
    session.rpc.Attach(fdmcSchema.get());
    session.resolved   = true;
    session.resolution = "Manual ForgeDriveMC schema";
  }
  if (!session.Compatible()) throw std::runtime_error("Incompatible ForgeDriveMC contract");
  session.automatic = false;
  auto  id          = operations.Begin("Launch", "start", device->resource);
  auto& tool        = Launch<LaunchFdmc>(device->resource, device->connection, device->inspector);
  operations.Finish(id, "ok");
  SetStatus(Style().colors.Info, "Launch " + device->resource);
  return tool;
}
void ForgeTool::Stop(LaunchFdmc& tool) { tool.Close(); }

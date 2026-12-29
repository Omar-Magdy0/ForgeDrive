#pragma once
#include "DaqTool.h"
#include "FdrpcTool.h"
#include "Mcp.h"
#include "util/rtplot/RtPlotImGui.h"
#include <thread>
class DaqTool::Session {
  FdrpcSession&                         rpc;
  std::function<void()>                 send;
  Convert                               conversion;
  std::shared_ptr<DaqTool>              daq = std::make_shared<DaqTool>();
  std::atomic<std::shared_ptr<DaqTool>> acquisition;
  struct View {
    std::unique_ptr<RtPlot::Recording> capture;
    std::unique_ptr<RtPlot::Scope>     scope;
  };
  View                     views[Daq::DaqMaxStreams];
  unsigned long long       pending{};
  size_t                   sync{};
  bool                     syncFailed{};
  std::jthread             plotting;
  std::future<std::string> exporting;
  std::string              exportError;
  unsigned long long       recordingId{};
  int                      bufferSeconds    = 30;
  char                     destination[512] = "daq.h5";
  bool                     Refresh();
  bool                     DiscoveryFailed() const { return syncFailed || daq->registry.Failed(); }
  RtPlot::Scope&           Scope(size_t stream) { return *views[stream].scope; }
  Mcp::Json                Call(const Mcp::Json& args);
public:
  Session(FdrpcSession& rpc, std::function<void()> send, Convert conversion = Physical) : rpc(rpc), send(std::move(send)), conversion(conversion) {}
  void Receive(std::span<const uint8_t> data) {
    if (auto tool = acquisition.load()) tool->Receive(data.data(), data.size());
  }
  void Lost() {
    if (auto tool = acquisition.load()) tool->Lost();
  }
  void Detach() {
    if (pending && rpc.Busy() && rpc.OperationId() == pending) rpc.Cancel("DAQ closed");
  }
  void        Poll();
  void        DrawControls(const ForgeStyle& style);
  size_t      StreamCount() const { return daq->configured ? daq->registry.Count() : 0; }
  const char* StreamName(size_t stream) const { return daq->registry[stream].desc.name; }
  void        DrawPlots(size_t stream);
  static void Register(Mcp& mcp, std::function<Session*(const std::string&)> find);
};

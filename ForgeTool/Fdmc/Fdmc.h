#pragma once
#include "DaqToolSession.h"
#include "FdrpcConnection.h"
class LaunchFdmc : public Launchable {
  std::shared_ptr<FdrpcConnection>     connection;
  std::shared_ptr<FdrpcTool> inspector;
  FdrpcTool& rpctool;
  DaqTool::Session                     daq{connection->rpc, [this] { Send(true); },
                                           [](unsigned id, const DaqChannel& ch, uint32_t bits) {
                         if (id == 4 && ch.format == DaqFormat_Int16) bits &= 0x7fff;
                         if (id == 17 && ch.format == DaqFormat_Int32) bits &= 0x7fffffff;
                         return DaqTool::Physical(id, ch, bits);
                                           }};
  bool                                 showDaq = true;
  bool                                 showRpc = true;
  std::array<bool, Daq::DaqMaxStreams> showPlots;
  void                                 DrawRpc();
public:
  LaunchFdmc(ForgeTool& fg, std::string name, std::shared_ptr<FdrpcConnection> session, std::shared_ptr<FdrpcTool> rpcTool)
      : Launchable(fg, "ForgeDriveMC", name), connection(std::move(session)), inspector(std::move(rpcTool)), rpctool(*inspector) {
    showPlots.fill(true);
    connection->SetDaq([this](auto data) { daq.Receive(data); }, [this] { daq.Lost(); });

  }
  IComm*            Connection() const { return connection->Connection(); }
  FdrpcTool&        RpcTool() { return rpctool; }
  void              Poll() override;
  void              Send(bool byName = false) { connection->Send(byName); }
  void              RenderImpl() override;
  DaqTool::Session& Daq() { return daq; }
  ~LaunchFdmc() override {
    connection->SetDaq({}, {});
    daq.Detach();
  }
};

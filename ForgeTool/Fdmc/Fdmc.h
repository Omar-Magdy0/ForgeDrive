#include "DaqTool.h"
#include "FdrpcTool.h"
#include "ForgeTool.h"
#include "util/rtplot/RtPlotImGui.h"
#include <atomic>
#include <memory>
#include <thread>
extern "C" {
#include "Abf.h"
}
class LaunchFdmc : public Launchable {
  FdrpcTool                             rpctool;
  std::shared_ptr<DaqTool>              daq = std::make_shared<DaqTool>();
  std::atomic<std::shared_ptr<DaqTool>> acquisition;
  struct View {
    std::unique_ptr<RtPlot::Recording> capture;
    std::unique_ptr<RtPlot::Scope>     scope;
  };
  View views[Daq::DaqMaxStreams];
  struct Reply {
    uint8_t data[ABF_MAX_PAYLOAD];
    size_t  size;
  };
  Reply                                   replies[32]{};
  Fd::Ring<Reply>                         incoming{replies};
  std::atomic<bool>                       lost{}, overflow{};
  std::jthread                            receiver;
  size_t                                  sync{};
  bool                                    syncFailed{};
  std::jthread                            plotting;
  int                                     bufferSeconds = 30;
  char                                    destination[512] = "daq.h5";
  void                                    Discover();
  void                                    RenderDaq();
  void                                    Receive(std::stop_token stop);
  Usbxch*                                 usb = nullptr;
  std::shared_ptr<TcpClient>              tcpClient;
  IComm*                                  comm = nullptr;
  std::shared_ptr<const std::atomic_bool> disconnected;
  AbfReader                               frame_reader;
  AbfRead                                 frame;
  std::vector<uint8_t>                    tx_buf;
  std::vector<uint8_t>                    b_buf;
  std::vector<uint8_t>                    rx_buf;
public:
  LaunchFdmc(ForgeTool& fg, std::string name)
      : Launchable(fg, "ForgeDriveMC", name), rpctool(fg, {FDMC_DIR, MIDDLEWARE_DIR "/Fdrpc", MIDDLEWARE_DIR "/Daq", "/usr/include"}, "Fdmc.proto") {
    tx_buf.resize(255);
    b_buf.resize(255);
    rx_buf.resize(1 << 15);
    frame.bBuf   = b_buf.data();
    frame.bBufSz = b_buf.capacity();
    Abf_InitReader(&frame_reader);
  }
  void FrameHdl(uint8_t id, std::span<uint8_t> data);
  void SetComm(IComm* comm_) {
    if (!comm_) return;
    comm         = comm_;
    disconnected = comm->DisconnectFlag();
    receiver     = std::jthread([this](std::stop_token stop) { Receive(stop); });
  }
  bool CheckDisconnected() {
    if (!disconnected || !disconnected->load()) return false;
    receiver.request_stop();
    if (receiver.joinable()) receiver.join();
    comm = nullptr;
    tcpClient.reset();
    usb  = nullptr;
    open = false;
    return true;
  }
  IComm*         Connection() const { return comm; }
  FdrpcTool&     RpcTool() { return rpctool; }
  bool           Attach(IComm* connection);
  void           Poll() override;
  void           Send(bool byName = false);
  void           RenderImpl() override;
  bool           Refresh();
  bool           DiscoveryFailed() const { return syncFailed || daq->registry.Failed(); }
  DaqTool&       Daq() { return *daq; }
  RtPlot::Scope& Scope(size_t stream) { return *views[stream].scope; }
  ~LaunchFdmc() override {
    receiver.request_stop();
    if (receiver.joinable()) receiver.join();
    rpctool.Cancel("Window closed");
  }
};

#include "FdrpcTool.h"
#include "ForgeTool.h"
#include <atomic>
#include <memory>
extern "C" {
#include "Abf.h"
}
class LaunchFdmc : public Launchable {
  FdrpcTool            rpctool;
  Usbxch* usb = nullptr;
  std::shared_ptr<TcpClient> tcpClient;
  IComm*               comm = nullptr;
  std::shared_ptr<const std::atomic_bool> disconnected;
  AbfReader            frame_reader;
  AbfRead              frame;
  std::vector<uint8_t> tx_buf;
  std::vector<uint8_t> b_buf;
  std::vector<uint8_t> rx_buf;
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
    comm = comm_;
    disconnected = comm->DisconnectFlag();
  }
  bool CheckDisconnected() {
    if (!disconnected || !disconnected->load()) return false;
    comm = nullptr;
    tcpClient.reset();
    usb = nullptr;
    open = false;
    return true;
  }
  IComm*     Connection() const { return comm; }
  FdrpcTool& RpcTool() { return rpctool; }
  bool       Attach(IComm* connection);
  void       Poll() override;
  void       Send(bool byName = false);
  void RenderImpl() override;
  ~LaunchFdmc() override { rpctool.Cancel("Window closed"); }
};

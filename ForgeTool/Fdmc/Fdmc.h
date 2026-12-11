#include "FdrpcTool.h"
#include "ForgeTool.h"
extern "C" {
#include "Abf.h"
}
class LaunchFdmc : public Launchable {
  FdrpcTool            rpctool;
  IComm*               comm;
  AbfReader            frame_reader;
  AbfRead              frame;
  std::vector<uint8_t> tx_buf;
  std::vector<uint8_t> b_buf;
  std::vector<uint8_t> rx_buf;
public:
  LaunchFdmc(ForgeTool& fg, std::string name)
      : Launchable(fg, "ForgeDriveMC", name), rpctool(fg,
                                                      {"/media/renderer/New Volume/Shared_data/ForgeDrive/ForgeDriveMC/Fdmc",
                                                       "/media/renderer/New Volume/Shared_data/ForgeDrive/fdlib/middleware/Fdrpc",
                                                       "/media/renderer/New Volume/Shared_data/ForgeDrive/fdlib/middleware/Daq",
                                                       "/usr/include"},
                                                      "fdmc.proto") {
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
    comm               = comm_;
    comm->OnDisconnect = [this]() {
      this->comm = nullptr;
      this->open = false;
    };
    comm->OnError = [this](int) {
      // Handle communication error
    };
  }
  void RenderImpl() override;
};
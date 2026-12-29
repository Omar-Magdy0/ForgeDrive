#pragma once
#include "FdrpcSession.h"
#include "Ring.h"
#include "TcpClient.h"
#include "Usbxch.h"
#include <thread>
extern "C" {
#include "Abf.h"
}
class FdrpcConnection {
  std::mutex                              daqMutex;
  std::function<void(std::span<uint8_t>)> samples;
  std::function<void()>                   lostFrame;
  struct Reply {
    uint8_t data[ABF_MAX_PAYLOAD];
    size_t  size;
  };
  Reply                                   replies[32]{};
  Fd::Ring<Reply>                         incoming{replies};
  std::atomic<bool>                       lost{}, overflow{};
  std::jthread                            receiver;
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
  Operations*                               history;
  unsigned long long                        updateOperation{};
  std::optional<std::string>                updateResult;
  FdrpcSession                              rpc;
  FdrpcRegistry::Handle                     bootstrap;
  std::unique_ptr<FdrpcSession::Message>    info;
  std::string                               identification = "Loading FdDev";
  std::string                               resolution;
  std::shared_future<FdrpcRegistry::Handle> loading;
  bool                                      automatic   = false;
  bool                                      resolved    = false;
  uint32_t                                  fingerprint = 0;
  std::string                               product;
  void                                      Identify();
  bool                                      Compatible() const;
  explicit FdrpcConnection(Operations* history = nullptr) : history(history), rpc(history) {
    tx_buf.resize(255);
    b_buf.resize(255);
    rx_buf.resize(1 << 15);
    frame.bBuf   = b_buf.data();
    frame.bBufSz = b_buf.capacity();
    Abf_InitReader(&frame_reader);
  }
  void SetDaq(decltype(samples) data, decltype(lostFrame) error) {
    std::lock_guard lock(daqMutex);
    samples   = std::move(data);
    lostFrame = std::move(error);
  }
private:
  void FrameHdl(uint8_t id, std::span<uint8_t> data);
  void SetComm(IComm* comm_) {
    if (!comm_ || comm) throw std::logic_error("Invalid connection");
    comm         = comm_;
    disconnected = comm->DisconnectFlag();
  }
public:
  void Start() {
    if (!comm || receiver.joinable()) throw std::logic_error("Invalid receiver state");
    receiver = std::jthread([this](std::stop_token stop) { Receive(stop); });
  }
  bool Disconnected() const { return lost || (disconnected && disconnected->load()); }
  bool CheckDisconnected() {
    if (!disconnected || !disconnected->load()) return false;
    receiver.request_stop();
    if (receiver.joinable()) receiver.join();
    comm = nullptr;
    tcpClient.reset();
    usb = nullptr;
    return true;
  }
  IComm*           Connection() const { return comm; }
  bool             Attach(IComm* connection);
  IComm::Bandwidth bandwidth;
  bool             Poll();
  void             Send(bool byName = true);
  ~FdrpcConnection() {
    receiver.request_stop();
    if (receiver.joinable()) receiver.join();
    rpc.Cancel("Session closed");
    if (updateOperation) history->Finish(updateOperation, "transport", "Session closed");
  }
};

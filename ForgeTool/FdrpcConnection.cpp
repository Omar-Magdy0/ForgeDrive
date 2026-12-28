#include "FdrpcConnection.h"
void FdrpcConnection::FrameHdl(uint8_t id, std::span<uint8_t> data) {
  if (id == AbfId_Rpc) {
    Reply reply{};
    reply.size = data.size();
    std::copy(data.begin(), data.end(), reply.data);
    if (!incoming.Push(reply)) overflow = true;
  } else if (id == AbfId_DaqCodec) {
    if (samples) samples(data);
  }
}
bool FdrpcConnection::Attach(IComm* connection) {
  if (comm || !connection) return false;
  for (auto& client : TcpClient::GetConnections())
    if (client.get() == connection) {
      tcpClient = client;
      SetComm(connection);
      return true;
    }
  for (auto& [device, info] : Usbxch::Snapshot())
    if (device == connection) {
      return Usbxch::WithConnection(device, [this, device](IComm& current) {
        usb = device;
        SetComm(&current);
        return true;
      });
    }
  return false;
}
void FdrpcConnection::Receive(std::stop_token stop) {
  while (!stop.stop_requested()) {
    size_t length = 0;
    if (usb) {
      if (!Usbxch::WithConnection(usb, [&](IComm& current) {
            length = current.Read(rx_buf);
            return true;
          })) {
        lost = true;
        return;
      }
    } else length = comm->Read(rx_buf);
    if (!length) {
      std::this_thread::sleep_for(std::chrono::milliseconds(1));
      continue;
    }
    size_t offset = 0;
    while (offset < length) {
      const auto event  = Abf_Read(&frame_reader, rx_buf.data() + offset, length - offset, &frame);
      offset           += frame.pos;
      if (event == AbfReadEvent_Frame) {
        const auto header = Abf_HdrDecode(frame.hdr);
        FrameHdl(header.id, {frame.bBuf, header.sz});
      } else if (event == AbfReadEvent_Err) {
        if (lostFrame) lostFrame();
      }
    }
  }
}
bool FdrpcConnection::Poll() {
  if (!comm || lost || CheckDisconnected()) {
    rpc.Cancel("Disconnected");
    return false;
  }
  if (overflow.exchange(false)) rpc.Cancel("RPC reply queue overflow");
  Reply reply;
  while (incoming.Pop(reply)) rpc.Process({reply.data, reply.size});
  rpc.Update();
  return true;
}
void FdrpcConnection::Send(bool byName) {
  if (!rpc.Call(tx_buf, byName)) throw std::runtime_error("Cannot encode RPC or busy");
  std::vector<uint8_t> packet(ABF_HDR_SZ);
  if (Abf_Write(packet.data(), tx_buf.data(), tx_buf.size(), AbfId_Rpc) != AbfErr_Ok) {
    rpc.Cancel("Framing failed");
    throw std::runtime_error("Framing failed");
  }
  packet.insert(packet.end(), tx_buf.begin(), tx_buf.end());
  auto write = [&](IComm& current) { return current.Write(packet); };
  if (!comm || CheckDisconnected() || !(usb ? Usbxch::WithConnection(usb, write) : write(*comm))) {
    rpc.Cancel("Write failed");
    throw std::runtime_error("Transport write failed");
  }
}

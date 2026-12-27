#include "Fdmc.h"
#include "Abf.h"
void LaunchFdmc::FrameHdl(uint8_t id, std::span<uint8_t> data) {
  switch (id) {
  case AbfId_Rpc: rpctool.Process(data); break;
  default: break;
  }
}
bool LaunchFdmc::Attach(IComm* connection) {
  for (auto& client : TcpClient::GetConnections())
    if (client.get() == connection) {
      SetComm(connection);
      return true;
    }
  for (auto& [device, info] : Usbxch::Snapshot())
    if (device == connection) {
      usb = true;
      return Usbxch::WithConnection(device, [this](IComm& current) {
        SetComm(&current);
        return true;
      });
    }
  return false;
}
void LaunchFdmc::Poll() {
  if (CheckDisconnected()) {
    rpctool.Cancel("Disconnected");
    return;
  }
  rpctool.Update();
  size_t length = 0;
  if (usb) {
    if (!Usbxch::WithConnection(static_cast<Usbxch*>(comm), [&](IComm& current) {
          length = current.Read(rx_buf);
          return true;
        })) {
      Close();
      rpctool.Cancel("Disconnected");
      return;
    }
  } else if (comm) length = comm->Read(rx_buf);
  if (CheckDisconnected()) {
    rpctool.Cancel("Disconnected");
    return;
  }
  if (length) {
    size_t offset = 0;
    while (offset < length) {
      AbfReadEvent e  = Abf_Read(&frame_reader, rx_buf.data() + offset, length - offset, &frame);
      offset         += frame.pos;
      if (e == AbfReadEvent_Frame) {
        AbfHdr h = Abf_HdrDecode(frame.hdr);
        FrameHdl(h.id, std::span<uint8_t>(frame.bBuf, h.sz));
      } else if (e == AbfReadEvent_Err) {
      }
    }
  }
}
void LaunchFdmc::Send(bool byName) {
  if (!rpctool.Call(tx_buf, byName)) throw std::runtime_error("Cannot encode RPC or busy");
  std::vector<uint8_t> packet(ABF_HDR_SZ);
  if (Abf_Write(packet.data(), tx_buf.data(), tx_buf.size(), AbfId_Rpc) != AbfErr_Ok) {
    rpctool.Cancel("Framing failed");
    throw std::runtime_error("Framing failed");
  }
  packet.insert(packet.end(), tx_buf.begin(), tx_buf.end());
  auto write = [&](IComm& current) { return current.Write(packet); };
  if (!comm || CheckDisconnected() || !(usb ? Usbxch::WithConnection(static_cast<Usbxch*>(comm), write) : write(*comm))) {
    rpctool.Cancel("Write failed");
    throw std::runtime_error("Transport write failed");
  }
}
void LaunchFdmc::RenderImpl() {
  const float spacing       = ImGui::GetStyle().ItemSpacing.x;
  const auto  avail         = ImGui::GetContentRegionAvail();
  const float minWidth      = 300.0f;
  const auto  renderRequest = [this](ImVec2 size) {
    if (rpctool.RenderRpcEx(size)) try {
        Send();
      } catch (const std::exception& e) { fg.SetStatus(Style().colors.Error, e.what()); }
  };
  if (avail.x >= 2.0f * minWidth + spacing) {
    // Horizontal
    const float width = (avail.x - spacing) * 0.5f;
    renderRequest(ImVec2(width, 0));
    ImGui::SameLine();
    rpctool.RenderRpcRet(ImVec2(width, 0));
  } else {
    // Vertical
    renderRequest(ImVec2(0, avail.y * 0.5f));
    ImGui::Separator();
    rpctool.RenderRpcRet(ImVec2(0, 0));
  }
}

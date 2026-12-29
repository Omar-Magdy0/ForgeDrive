#include "FdrpcConnection.h"
void FdrpcConnection::FrameHdl(uint8_t id, std::span<uint8_t> data) {
  if (id == AbfId_Rpc) {
    Reply reply{};
    reply.size = data.size();
    std::copy(data.begin(), data.end(), reply.data);
    if (!incoming.Push(reply)) overflow = true;
  } else if (id == AbfId_DaqCodec) {
    std::lock_guard lock(daqMutex);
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
        std::lock_guard lock(daqMutex);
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
  const auto now = IComm::Clock::now();
  if (usb) {
    if (!Usbxch::WithConnection(usb, [&](IComm& current) {
          bandwidth = current.SampleBandwidth(now);
          return true;
        }))
      return false;
  } else bandwidth = comm->SampleBandwidth(now);
  if (overflow.exchange(false)) rpc.Cancel("RPC reply queue overflow");
  Reply reply;
  while (incoming.Pop(reply)) rpc.Process({reply.data, reply.size});
  rpc.Update();
  if (updateResult) {
    auto error = std::move(*updateResult);
    updateResult.reset();
    if (error.empty()) {
      try {
        Send(true);
        rpc.OnReply([this](const FdrpcSession::Message*) {
          for (const auto& row : history->Records())
            if (row.id == rpc.OperationId()) {
              history->Finish(updateOperation, row.status, row.detail);
              break;
            }
          updateOperation = 0;
        });
      } catch (const std::exception& e) { error = e.what(); }
    }
    if (!error.empty()) {
      history->Finish(updateOperation, "invalid", error);
      updateOperation = 0;
    }
  }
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
void FdrpcConnection::Identify() {
  auto methods = rpc.Search("fddev.v1.FdDev.GetDeviceInfo", true);
  if (methods.size() != 1 || FdrpcSession::GetRpcId(methods.front()) != 8032) throw std::runtime_error("Invalid FdDev bootstrap");
  const auto* type             = methods.front()->output_type();
  const auto* productField     = type->FindFieldByName("product");
  const auto* fingerprintField = type->FindFieldByName("schemaFingerprint");
  if (!productField || productField->is_repeated() || productField->type() != FdrpcSession::Field::TYPE_STRING || !fingerprintField ||
      fingerprintField->is_repeated() || fingerprintField->type() != FdrpcSession::Field::TYPE_UINT32)
    throw std::runtime_error("Invalid FdDev DeviceInfo");
  identification = "Identifying";
  rpc.Prepare(methods.front(), "{}");
  rpc.OnReply([this, productField, fingerprintField](const FdrpcSession::Message* message) {
    if (!message) {
      identification = rpc.dispatchErr.back();
      automatic      = false;
      return;
    }
    info.reset(message->New());
    info->CopyFrom(*message);
    const auto* reflection = info->GetReflection();
    product                = reflection->GetString(*info, productField);
    fingerprint            = reflection->GetUInt32(*info, fingerprintField);
    identification         = "Identified";
  });
  Send(true);
}
bool FdrpcConnection::Compatible() const {
  struct RequiredMethod {
    const char* name;
    uint32_t    id;
    const char* input;
    const char* output;
  };
  constexpr RequiredMethod required[] = {
      {"Fdmc.Fdmc.GetPid", 13, "Fdmc.GetPidArg", "Fdmc.Pid"},         {"Daq.Daq.GetRegistry", 8000, "Fdrpc.Empty", "Daq.RegistryInfo"},
      {"Daq.Daq.GetStream", 8001, "Daq.DaqId", "Daq.StreamRet"},      {"Daq.Daq.GetChannel", 8002, "Daq.DaqId", "Daq.ChannelRet"},
      {"Daq.Daq.StreamSync", 8003, "Daq.DaqId", "Daq.StreamSyncRet"},
  };
  for (const auto& [name, id, input, output] : required) {
    auto methods = rpc.Search(name, true);
    if (methods.size() != 1) return false;
    auto* method = methods.front();
    if (FdrpcSession::GetRpcId(method) != id || method->input_type()->full_name() != input || method->output_type()->full_name() != output) return false;
  }
  return true;
}

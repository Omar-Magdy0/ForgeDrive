#include "Fdmc.h"
#include "Abf.h"
void LaunchFdmc::FrameHdl(uint8_t id, std::span<uint8_t> data) {
  if (id == AbfId_Rpc) {
    Reply reply{};
    reply.size = data.size();
    std::copy(data.begin(), data.end(), reply.data);
    if (!incoming.Push(reply)) overflow = true;
  } else if (id == AbfId_DaqCodec) {
    if (auto tool = acquisition.load()) tool->Receive(data.data(), data.size());
  }
}
bool LaunchFdmc::Attach(IComm* connection) {
  for (auto& client : TcpClient::GetConnections())
    if (client.get() == connection) {
      tcpClient = client;
      SetComm(connection);
      return true;
    }
  for (auto& [device, info] : Usbxch::Snapshot())
    if (device == connection) {
      usb = device;
      return Usbxch::WithConnection(device, [this](IComm& current) {
        SetComm(&current);
        return true;
      });
    }
  return false;
}
void LaunchFdmc::Receive(std::stop_token stop) {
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
        if (auto tool = acquisition.load()) tool->Lost();
      }
    }
  }
}
void LaunchFdmc::Poll() {
  if (lost || CheckDisconnected()) {
    Close();
    rpctool.Cancel("Disconnected");
    return;
  }
  if (overflow.exchange(false)) rpctool.Cancel("RPC reply queue overflow");
  Reply reply;
  while (incoming.Pop(reply)) rpctool.Process({reply.data, reply.size});
  rpctool.Update();
  daq->UpdateRecording();
  Discover();
}
bool LaunchFdmc::Refresh() {
  if (rpctool.Busy() || daq->Busy() || daq->Recording()) return false;
  acquisition.store(nullptr);
  plotting = {};
  for (auto& view : views) view = {};
  daq        = std::make_shared<DaqTool>();
  sync       = 0;
  syncFailed = false;
  return true;
}
void LaunchFdmc::Discover() {
  auto& registry = daq->registry;
  if (DiscoveryFailed() || rpctool.Busy()) return;
  if (registry.Ready() && !acquisition.load()) {
    daq->Configure([](unsigned id, const DaqChannel& ch, uint32_t bits) {
      if (id == 4 && ch.format == DaqFormat_Int16) bits &= 0x7fff;
      if (id == 17 && ch.format == DaqFormat_Int32) bits &= 0x7fffffff;
      return DaqTool::Physical(id, ch, bits);
    });
    acquisition.store(daq);
    if (registry.Count()) {
      for (size_t i = 0; i < registry.Count(); ++i) {
        auto& view              = views[i];
        view.capture            = std::make_unique<RtPlot::Recording>(*daq->streams[i].plot);
        view.scope              = std::make_unique<RtPlot::Scope>(*view.capture);
        view.scope->captureOnly = true;
      }
      plotting = std::jthread([tool = daq](std::stop_token stop) {
        while (!stop.stop_requested()) {
          tool->UpdatePlot();
          std::this_thread::sleep_for(std::chrono::milliseconds(5));
        }
      });
    }
  }
  if (registry.Ready() && sync >= registry.Count()) return;
  const auto  method  = registry.Method();
  const char* name    = method == 8000 ? "Daq.GetRegistry" : method == 8001 ? "Daq.GetStream" : method == 8002 ? "Daq.GetChannel" : "Daq.StreamSync";
  const auto  matches = rpctool.Search(name, true);
  if (matches.size() != 1) {
    syncFailed = true;
    return;
  }
  try {
    const auto address = method ? registry.Address() : Daq::DaqMakeId(sync, 0);
    rpctool.Prepare(matches.front(), method == 8000 ? "{}" : R"({"daqId":)" + std::to_string(address) + "}");
    rpctool.OnReply([this, method](const FdrpcTool::Message* result) {
      if (!result) {
        syncFailed = true;
        return;
      }
      auto bytes = result->SerializeAsString();
      if (method) daq->registry.Descriptor(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size());
      else if (bytes.empty()) ++sync;
      else syncFailed = true;
    });
    Send(true);
  } catch (const std::exception& e) {
    syncFailed = true;
    daq->error = e.what();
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
  if (!comm || CheckDisconnected() || !(usb ? Usbxch::WithConnection(usb, write) : write(*comm))) {
    rpctool.Cancel("Write failed");
    throw std::runtime_error("Transport write failed");
  }
}
void LaunchFdmc::RenderImpl() {
  if (!ImGui::BeginTabBar("Tools")) return;
  if (ImGui::BeginTabItem("DAQ")) {
    RenderDaq();
    ImGui::EndTabItem();
  }
  if (ImGui::BeginTabItem("RPC")) {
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
    ImGui::EndTabItem();
  }
  ImGui::EndTabBar();
}
void LaunchFdmc::RenderDaq() {
  if (ImGui::Button("Refresh registry")) Refresh();
  if (DiscoveryFailed()) ImGui::TextUnformatted("DAQ discovery or synchronization failed");
  if (!daq->configured || !daq->registry.Count()) {
    ImGui::TextUnformatted(daq->registry.Ready() ? "No streams" : "Discovering streams");
    return;
  }
  auto stats = daq->Stats();
  ImGui::Text("Packets %llu  Errors %llu  Waiting %llu  Displayed rows %llu", (unsigned long long)daq->packets.load(), (unsigned long long)daq->errors.load(),
              (unsigned long long)daq->waiting.load(), (unsigned long long)daq->plotted.load());
  ImGui::InputText("Recording path", destination, sizeof destination);
  ImGui::BeginDisabled(daq->Busy());
  if (daq->Recording()) {
    if (ImGui::Button("Stop recording")) daq->Stop();
    ImGui::SameLine();
    ImGui::Text("%.1f s", std::chrono::duration<double>(DaqTool::Clock::now() - daq->recordingStart).count());
  } else if (ImGui::Button("Start recording") && !daq->Start(destination)) daq->error = "Select signals and a destination";
  ImGui::EndDisabled();
  ImGui::Text("Written %llu  Dropped %llu  Queue %llu  Peak %llu", (unsigned long long)stats.persistedRows, (unsigned long long)stats.droppedRows,
              (unsigned long long)stats.queuedRows, (unsigned long long)stats.peakRows);
  if (daq->Busy()) ImGui::TextUnformatted("Updating recording");
  if (!daq->error.empty()) ImGui::TextWrapped("%s", daq->error.c_str());
  for (size_t i = 0; i < daq->registry.Count(); ++i) {
    auto& stream = daq->streams[i];
    auto& source = daq->registry[i];
    ImGui::PushID(int(i));
    if (ImGui::TreeNode(source.desc.name, "%s  %u Hz  Rows %llu  Missing %llu  Display skips %llu", source.desc.name, stream.rate.load(),
                        (unsigned long long)stream.rows.load(), (unsigned long long)stream.missing.load(), (unsigned long long)stream.skipped.load())) {
      for (size_t j = 0; j < source.desc.channelCount; ++j) {
        ImGui::PushID(int(j));
        ImGui::BeginDisabled(daq->Recording() || daq->Busy());
        ImGui::Checkbox("Record", &stream.selected[j]);
        ImGui::EndDisabled();
        ImGui::SameLine();
        const auto& ch = source.channels[j];
        ImGui::Text("%s [%s]  Format %d  Scale %g  Offset %g", ch.name, ch.unit, ch.format, ch.scale, ch.offset);
        ImGui::PopID();
      }
      ImGui::TreePop();
    }
    ImGui::PopID();
  }
  if (ImGui::BeginTabBar("Streams")) {
    for (size_t i = 0; i < daq->registry.Count(); ++i) {
      ImGui::PushID(int(i));
      if (ImGui::BeginTabItem(daq->registry[i].desc.name)) {
        Scope(i).Draw();
        ImGui::EndTabItem();
      }
      ImGui::PopID();
    }
    ImGui::EndTabBar();
  }
}

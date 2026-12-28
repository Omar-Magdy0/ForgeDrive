#include "Fdmc.h"
#include "Abf.h"
#include <ImGuiFileDialog.h>
#include <cstdio>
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
  const auto packets = daq->packets.load();
  const auto errors = daq->errors.load();
  const auto waiting = daq->waiting.load();
  const auto plotted = daq->plotted.load();
  ImGui::Text("Packets %s  Errors %s  Waiting %s  Displayed rows %s", RtPlot::FormatCount(packets).c_str(), RtPlot::FormatCount(errors).c_str(),
              RtPlot::FormatCount(waiting).c_str(), RtPlot::FormatCount(plotted).c_str());
  if (ImGui::IsItemHovered())
    ImGui::SetTooltip("Packets %llu  Errors %llu  Waiting %llu  Displayed rows %llu", (unsigned long long)packets, (unsigned long long)errors,
                      (unsigned long long)waiting, (unsigned long long)plotted);
  const bool active = daq->Recording();
  const bool busy = daq->Busy();
  ImGui::SameLine();
  if (ImGui::Button("Recording")) ImGui::OpenPopup("Recording");
  if (active) {
    ImGui::SameLine();
    if (ImGui::Button("Stop recording")) daq->Stop();
    ImGui::SameLine();
    ImGui::Text("%.5g s", std::chrono::duration<double>(DaqTool::Clock::now() - daq->recordingStart).count());
  } else if (busy) {
    ImGui::SameLine();
    ImGui::TextUnformatted("Updating recording");
  }
  if (stats.capacityRows) {
    ImGui::SameLine();
    ImGui::Text("Written %s  Dropped %s  Queue %.1f%%", RtPlot::FormatCount(stats.persistedRows).c_str(),
                RtPlot::FormatCount(stats.droppedRows).c_str(), 100.0 * stats.queuedRows / stats.capacityRows);
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("Accepted %llu  Written %llu  Dropped %llu\nQueue %llu / %zu  Peak %llu  %.0f rows/s",
                        (unsigned long long)stats.acceptedRows, (unsigned long long)stats.persistedRows, (unsigned long long)stats.droppedRows,
                        (unsigned long long)stats.queuedRows, stats.capacityRows, (unsigned long long)stats.peakRows, stats.rowsPerSecond);
  }
  const auto key = "DAQ recording path##" + std::to_string(ImGui::GetID("path"));
  auto* dialog = ImGuiFileDialog::Instance();
  if (ImGui::BeginPopup("Recording")) {
    ImGui::BeginDisabled(active || busy);
    ImGui::SetNextItemWidth(260);
    ImGui::InputText("##destination", destination, sizeof destination);
    ImGui::SameLine();
    if (ImGui::Button("Browse")) {
      IGFD::FileDialogConfig config;
      config.path = ".";
      config.fileName = "daq.h5";
      config.flags = ImGuiFileDialogFlags_Modal;
      dialog->OpenDialog(key, "Select a new HDF5 file", ".h5", config);
    }
    size_t selected = 0;
    for (size_t i = 0; i < daq->registry.Count(); ++i)
      for (size_t j = 0; j < daq->registry[i].desc.channelCount; ++j) selected += daq->streams[i].selected[j];
    ImGui::SetNextItemWidth(180);
    const auto label = std::to_string(selected) + " selected";
    if (ImGui::BeginCombo("Record signals", label.c_str())) {
      for (size_t i = 0; i < daq->registry.Count(); ++i) {
        const auto& source = daq->registry[i];
        ImGui::PushID(int(i));
        ImGui::SeparatorText(source.desc.name);
        for (size_t j = 0; j < source.desc.channelCount; ++j) {
          ImGui::PushID(int(j));
          ImGui::Checkbox(source.channels[j].name, &daq->streams[i].selected[j]);
          ImGui::PopID();
        }
        ImGui::PopID();
      }
      ImGui::EndCombo();
    }
    ImGui::SetNextItemWidth(120);
    ImGui::InputInt("Buffer seconds", &bufferSeconds);
    bufferSeconds = std::clamp(bufferSeconds, 1, 60);
    size_t maxRate = 0, width = 0, throughput = 0;
    for (size_t i = 0; i < daq->registry.Count(); ++i) {
      const auto& stream = daq->streams[i];
      size_t channels = 0;
      for (size_t j = 0; j < daq->registry[i].desc.channelCount; ++j) channels += stream.selected[j];
      if (!channels) continue;
      const size_t row = 17 + 4 * channels;
      const size_t rate = stream.rate.load();
      width += row;
      throughput += row * rate;
      maxRate = std::max(maxRate, rate);
    }
    const size_t batches = std::clamp<size_t>((maxRate * bufferSeconds + 1023) / 1024, 8, 1024);
    ImGui::Text("Estimated %.2f MiB  %.2f MiB/s", (batches * 1024 + 1) * width / 1048576.0, throughput / 1048576.0);
    ImGui::BeginDisabled(!selected || !destination[0]);
    if (ImGui::Button("Start recording") && daq->Start(destination, batches)) ImGui::CloseCurrentPopup();
    ImGui::EndDisabled();
    ImGui::EndDisabled();
    ImGui::EndPopup();
  }
  if (dialog->Display(key)) {
    if (dialog->IsOk() && !active && !busy) {
      const auto path = dialog->GetFilePathName();
      if (path.size() < sizeof destination) std::snprintf(destination, sizeof destination, "%s", path.c_str());
      else destination[0] = 0;
    }
    dialog->Close();
  }
  if (!daq->error.empty()) ImGui::TextWrapped("%s", daq->error.c_str());
  for (size_t i = 0; i < daq->registry.Count(); ++i) {
    auto& stream = daq->streams[i];
    auto& source = daq->registry[i];
    ImGui::PushID(int(i));
    const auto rows = stream.rows.load();
    const auto missing = stream.missing.load();
    const auto skipped = stream.skipped.load();
    const bool open = ImGui::TreeNode(source.desc.name, "%s  %s Hz  Rows %s  Missing %s  Display skips %s", source.desc.name,
                                      RtPlot::FormatCount(stream.rate.load()).c_str(), RtPlot::FormatCount(rows).c_str(),
                                      RtPlot::FormatCount(missing).c_str(), RtPlot::FormatCount(skipped).c_str());
    if (ImGui::IsItemHovered())
      ImGui::SetTooltip("Rows %llu  Missing %llu  Display skips %llu", (unsigned long long)rows, (unsigned long long)missing, (unsigned long long)skipped);
    if (open) {
      for (size_t j = 0; j < source.desc.channelCount; ++j) {
        ImGui::PushID(int(j));
        const auto& ch = source.channels[j];
        ImGui::Text("%s [%s]  Format %d  Scale %s  Offset %s", ch.name, ch.unit, ch.format, RtPlot::FormatNumber(ch.scale).c_str(), RtPlot::FormatNumber(ch.offset).c_str());
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Scale %.17g  Offset %.17g", ch.scale, ch.offset);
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

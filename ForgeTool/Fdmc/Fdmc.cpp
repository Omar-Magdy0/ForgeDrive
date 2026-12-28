#include "Fdmc.h"
#include "Abf.h"
#include <imgui_internal.h>
#include <span>
void LaunchFdmc::FrameHdl(uint8_t id, std::span<uint8_t> data) {
  if (id == AbfId_Rpc) {
    Reply reply{};
    reply.size = data.size();
    std::copy(data.begin(), data.end(), reply.data);
    if (!incoming.Push(reply)) overflow = true;
  } else if (id == AbfId_DaqCodec) {
    daq.Receive(data);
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
        daq.Lost();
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
  daq.Poll();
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
namespace {
struct Panel {
  std::string name;
  bool& shown;
};

ImGuiWindowClass RegionClass(ImGuiID region) {
  ImGuiWindowClass result;
  result.ClassId = region;
  result.DockingAllowUnclassed = false;
  return result;
}

void ReclaimEmptySpace(ImGuiDockNode* root) {
  // ImGui keeps the central leaf visible even when its last tab moves elsewhere.
  ImGuiDockNode* empty = nullptr;
  ImGuiDockNode* occupied = nullptr;
  const auto visit = [&](auto&& self, ImGuiDockNode* node) -> void {
    if (node->IsSplitNode()) {
      self(self, node->ChildNodes[0]);
      self(self, node->ChildNodes[1]);
    } else if (node->IsCentralNode() && node->IsEmpty()) {
      empty = node;
    } else if (!node->IsEmpty()) {
      occupied = node;
    }
  };
  visit(visit, root);
  if (!empty || !occupied) return;
  empty->SetLocalFlags(empty->LocalFlags & ~ImGuiDockNodeFlags_CentralNode);
  occupied->SetLocalFlags(occupied->LocalFlags | ImGuiDockNodeFlags_CentralNode);
  ImGui::DockBuilderRemoveNode(empty->ID);
}

void DockRegion(ImGuiID region, ImGuiDir direction, const std::string& first, const std::string& second) {
  if (auto* root = ImGui::DockBuilderGetNode(region)) {
    ReclaimEmptySpace(root);
  } else {
    ImGui::DockBuilderAddNode(region, ImGuiDockNodeFlags_DockSpace);
    ImGui::DockBuilderSetNodeSize(region, ImGui::GetContentRegionAvail());
    ImGuiID a, b;
    ImGui::DockBuilderSplitNode(region, direction, 0.5f, &a, &b);
    ImGui::DockBuilderDockWindow(first.c_str(), a);
    ImGui::DockBuilderDockWindow(second.c_str(), b);
    ImGui::DockBuilderFinish(region);
  }
  const auto cls = RegionClass(region);
  ImGui::DockSpace(region, {}, ImGuiDockNodeFlags_NoUndocking, &cls);
}

bool BeginPanel(ImGuiID region, const Panel& panel) {
  // Reject stale floating or foreign placements before Begin can create a platform window.
  const auto* window = ImGui::FindWindowByName(panel.name.c_str());
  const auto* settings = window ? nullptr : ImGui::FindWindowSettingsByID(ImHashStr(panel.name.c_str()));
  const ImGuiID dock = window ? window->DockId : (settings ? settings->DockId : 0);
  auto* node = ImGui::DockBuilderGetNode(dock);
  if (!node || !node->IsLeafNode() || ImGui::DockNodeGetRootNode(node)->ID != region) {
    node = ImGui::DockBuilderGetCentralNode(region);
    if (!node) {
      node = ImGui::DockBuilderGetNode(region);
      while (node->IsSplitNode()) node = node->ChildNodes[0];
    }
    ImGui::SetNextWindowDockID(node->ID, ImGuiCond_Always);
  }
  const auto cls = RegionClass(region);
  ImGui::SetNextWindowClass(&cls);
  ImGui::SetNextWindowViewport(ImGui::GetWindowViewport()->ID);
  return ImGui::Begin(panel.name.c_str(), &panel.shown, ImGuiWindowFlags_NoMove);
}

// Native tab dragging starts by undocking. Offer the same split and tab operations
// through the menu while keeping both source and destination inside one dockspace.
void LayoutMenu(const char* label, ImGuiID region, std::span<const Panel> panels) {
  if (!ImGui::BeginMenu(label)) return;
  for (const auto& source : panels) {
    if (!source.shown || !ImGui::BeginMenu(source.name.c_str())) continue;
    for (const auto& target : panels) {
      if (&source == &target || !target.shown || !ImGui::BeginMenu(target.name.c_str())) continue;
      auto* from = ImGui::FindWindowByName(source.name.c_str());
      auto* to = ImGui::FindWindowByName(target.name.c_str());
      if (from && to && from->DockNode && to->DockNode &&
          ImGui::DockNodeGetRootNode(from->DockNode)->ID == region && ImGui::DockNodeGetRootNode(to->DockNode)->ID == region) {
        const auto move = [&](const char* action, ImGuiDir direction) {
          if (!ImGui::MenuItem(action, nullptr, false, direction != ImGuiDir_None || from->DockId != to->DockId)) return;
          // Removing the last tab can merge nodes and change the target's ID.
          ImGui::DockBuilderDockWindow(source.name.c_str(), 0);
          ImGuiID destination = to->DockId;
          if (direction != ImGuiDir_None)
            destination = ImGui::DockBuilderSplitNode(destination, direction, 0.5f, nullptr, nullptr);
          ImGui::DockBuilderDockWindow(source.name.c_str(), destination);
          ImGui::DockBuilderFinish(region);
        };
        move("Group as tabs", ImGuiDir_None);
        move("Left of", ImGuiDir_Left);
        move("Right of", ImGuiDir_Right);
        move("Above", ImGuiDir_Up);
        move("Below", ImGuiDir_Down);
      }
      ImGui::EndMenu();
    }
    ImGui::EndMenu();
  }
  ImGui::EndMenu();
}
} // namespace

void LaunchFdmc::RenderImpl() {
  const ImGuiID tools = ImGui::GetID("Tools");
  const ImGuiID plots = ImGui::GetID("Visualization");
  const auto available = ImGui::GetContentRegionAvail();
  const float width = available.x - ImGui::GetStyle().ItemSpacing.x;
  if (!visible || available.y <= 0 || width < 200) {
    for (ImGuiID region : {tools, plots})
      if (ImGui::DockBuilderGetNode(region)) ImGui::DockSpace(region, {}, ImGuiDockNodeFlags_KeepAliveOnly);
    return;
  }

  const auto panelName = [this](const char* title, const std::string& id) {
    return std::string(title) + "###" + windowName + "/" + id;
  };
  const Panel controls[] = {{panelName("DAQ", "daq"), showDaq}, {panelName("RPC", "rpc"), showRpc}};
  const auto plotName = [&](size_t i) {
    return panelName(i < daq.StreamCount() ? daq.StreamName(i) : "Plot", "plot/" + std::to_string(i));
  };
  std::vector<Panel> streams;
  streams.reserve(daq.StreamCount());
  for (size_t i = 0; i < daq.StreamCount(); ++i) streams.push_back({plotName(i), showPlots[i]});

  ImGui::PushStyleVar(ImGuiStyleVar_WindowMinSize, ImVec2(100, 100));
  if (ImGui::BeginMenuBar()) {
    if (ImGui::BeginMenu("View")) {
      for (const auto& panel : controls) ImGui::MenuItem(panel.name.c_str(), nullptr, &panel.shown);
      ImGui::Separator();
      for (const auto& panel : streams) ImGui::MenuItem(panel.name.c_str(), nullptr, &panel.shown);
      ImGui::EndMenu();
    }
    if (ImGui::BeginMenu("Layout")) {
      LayoutMenu("Tools", tools, controls);
      LayoutMenu("Visualization", plots, streams);
      ImGui::EndMenu();
    }
    ImGui::EndMenuBar();
  }

  ImGui::SetNextWindowSizeConstraints({100, 0}, {width - 100, FLT_MAX});
  ImGui::BeginChild("Tool region", {width * 0.25f, 0}, ImGuiChildFlags_ResizeX, ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
  DockRegion(tools, ImGuiDir_Up, controls[0].name, controls[1].name);
  ImGui::EndChild();
  ImGui::SameLine();
  DockRegion(plots, ImGuiDir_Left, plotName(0), plotName(1));
  ImGui::PopStyleVar();

  if (showDaq) {
    if (BeginPanel(tools, controls[0])) daq.DrawControls(Style());
    ImGui::End();
  }
  if (showRpc) {
    if (BeginPanel(tools, controls[1])) DrawRpc();
    ImGui::End();
  }
  for (size_t i = 0; i < streams.size(); ++i) {
    if (!streams[i].shown) continue;
    if (BeginPanel(plots, streams[i])) daq.DrawPlots(i);
    ImGui::End();
  }
}

void LaunchFdmc::DrawRpc() {
  const float spacing       = ImGui::GetStyle().ItemSpacing.x;
  const auto  avail         = ImGui::GetContentRegionAvail();
  const float minWidth      = 300.0f;
  const auto  renderRequest = [this](ImVec2 size) {
    if (!rpctool.RenderRpcEx(size)) return;
    try {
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

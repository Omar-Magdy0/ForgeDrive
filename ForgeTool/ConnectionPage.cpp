#include "Fdmc.h"
#include "ForgeTool.h"
#include <ImGuiFileDialog.h>
#include <format>
// --------------------------------------------------
// Connections list
// --------------------------------------------------
constexpr GridConfig card_grid   = {.minItemWidth = 160, .spacingX = 12, .spacingY = 12, .maxColumns = 6};
constexpr int        card_height = 170;
void ForgeTool::DrawDevice(IComm* comm) {
  if (auto* device = FindDevice(comm)) {
    auto& session = *device->connection;
    ImGui::SeparatorText("Identification");
    ImGui::TextWrapped("%s", session.identification.c_str());
    if (session.info && ImGui::BeginTable("DeviceInfo", 2, ImGuiTableFlags_SizingStretchProp | ImGuiTableFlags_NoSavedSettings)) {
      const auto* type = session.info->GetDescriptor();
      const auto* reflection = session.info->GetReflection();
      auto beginRow = [](const char* label) {
        ImGui::TableNextRow();
        ImGui::TableNextColumn();
        ImGui::TextDisabled("%s", label);
        ImGui::TableNextColumn();
      };
      auto row = [&](const char* label, const std::string& value) {
        beginRow(label);
        ImGui::TextWrapped("%s", value.empty() ? "—" : value.c_str());
      };
      row("Product", session.product);
      for (const auto& [label, name] : {std::pair{"Firmware", "firmwareVersion"}, {"Target", "target"}}) {
        const auto* field = type->FindFieldByName(name);
        if (field && !field->is_repeated() && field->type() == FdrpcSession::Field::TYPE_STRING)
          row(label, reflection->GetString(*session.info, field));
      }
      const auto* revision = type->FindFieldByName("hardwareRevision");
      if (revision && !revision->is_repeated() && revision->type() == FdrpcSession::Field::TYPE_UINT32)
        row("Hardware revision", std::to_string(reflection->GetUInt32(*session.info, revision)));
      const auto* uid = type->FindFieldByName("uid");
      if (uid && !uid->is_repeated() && uid->type() == FdrpcSession::Field::TYPE_FIXED64) {
        const auto value = reflection->GetUInt64(*session.info, uid);
        beginRow("Device UID");
        if (!value) {
          ImGui::TextUnformatted("—");
        } else {
          const auto full = std::format("0x{:016X}", value);
          ImGui::Text("%.6s…%s", full.c_str(), full.c_str() + 14);
          if (ImGui::IsItemHovered()) {
            ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
            auto* storage = ImGui::GetStateStorage();
            const auto key = ImGui::GetID(full.c_str());
            const auto now = static_cast<float>(ImGui::GetTime());
            if (ImGui::IsItemClicked()) {
              ImGui::SetClipboardText(full.c_str());
              storage->SetFloat(key, now + 1.5f);
            }
            ImGui::SetTooltip("%s\n%s", full.c_str(), storage->GetFloat(key) > now ? "Copied" : "Click to copy");
          }
        }
      }
      ImGui::EndTable();
    }
    if (session.info || !session.resolution.empty()) {
      ImGui::Spacing();
      ImGui::SeparatorText("Schema");
      if (session.info) ImGui::Text("Fingerprint   0x%08X", session.fingerprint);
      ImGui::TextWrapped("%s", session.resolution.c_str());
    }
    if (!session.resolved && !session.loading.valid() && !session.automatic) {
      ImGui::Spacing();
      const auto key = "Schema##" + std::to_string(ImGui::GetID(comm));
      auto* dialog = ImGuiFileDialog::Instance();
      if (ImGui::Button("Load schema")) {
        IGFD::FileDialogConfig config;
        config.path = ".";
        config.flags = ImGuiFileDialogFlags_Modal;
        dialog->OpenDialog(key, "Load schema", ".desc", config);
      }
      if (dialog->Display(key)) {
        const bool accepted = dialog->IsOk();
        const auto path = dialog->GetFilePathName();
        dialog->Close();
        if (!accepted) return;
        try {
          LoadSchema(comm, path);
        } catch (const std::exception& e) { SetStatus(Style().colors.Error, e.what()); }
      }
    }
  }
}
void ForgeTool::DrawDevices() {
  if (devices.empty()) {
    ImGui::TextDisabled("No connected devices");
    return;
  }
  if (!GridBegin("Devices", {.minItemWidth = 260})) return;
  for (auto& [comm, device] : devices) {
    if (!GridItem()) continue;
    bool selected = false;
    if (CardBegin(ImGui::GetID(comm), Style(), selected, {}, 1, true)) {
      ImGui::TextWrapped("%s", device.resource.c_str());
      ImGui::TextDisabled("%s", device.connection->Disconnected() ? "Disconnected" : "Connected");
      DrawDevice(comm);
    }
    CardEnd();
  }
  GridEnd();
}
static std::string FormatBytes(double bytes) {
  if (bytes >= 1e6) return std::format("{:.4g} MB", bytes / 1e6);
  if (bytes >= 1e3) return std::format("{:.4g} kB", bytes / 1e3);
  return std::format("{:.4g} B", bytes);
}
void ConnectionPage::DrawLaunchBar(IComm* comm, std::function<void()> Disconnect) {
  if (auto* device = fg.FindDevice(comm)) {
    const auto& stats = device->connection->bandwidth;
    ImGui::PushFont(fg.Style().fonts.S);
    ImGui::Text("RX %s/s   %s", FormatBytes(stats.rxRate).c_str(), FormatBytes(stats.rx).c_str());
    ImGui::Text("TX %s/s   %s", FormatBytes(stats.txRate).c_str(), FormatBytes(stats.tx).c_str());
    ImGui::PopFont();
  }
  auto  avail        = ImGui::GetContentRegionAvail();
  float spacing      = ImGui::GetStyle().ItemSpacing.x;
  float buttonWidth  = (avail.x - spacing * 2) / 3.0f;
  float buttonHeight = ImGui::GetFrameHeight();
  ImGui::PushFont(fg.Style().fonts.IconM);
  ImGui::SetCursorPosY(ImGui::GetCursorPosY() + avail.y - buttonHeight);
  if (ImGui::Button(ICON_FA_LINK_SLASH, ImVec2(buttonWidth, 0))) Disconnect();
  ImGui::SameLine();
  if (ImGui::Button(ICON_FA_CIRCLE_INFO, ImVec2(buttonWidth, 0))) ImGui::OpenPopup("Device");
  ImGui::PopFont();
  ImGui::SetNextWindowSize({24 * ImGui::GetFontSize(), 0});
  if (ImGui::BeginPopup("Device")) {
    fg.DrawDevice(comm);
    ImGui::EndPopup();
  }
  ImGui::PushFont(fg.Style().fonts.IconM);
  ImGui::SameLine();
  if (ImGui::Button(ICON_FA_ARROW_UP_RIGHT_FROM_SQUARE, ImVec2(buttonWidth, 0))) {
    try {
      fg.Start(comm);
    } catch (const std::exception& e) { fg.SetStatus(fg.Style().colors.Error, e.what()); }
  }
  ImGui::PopFont();
}
void ConnectionPage::DrawUsbCard(const UsbDeviceInfo& info, ImVec2 dim, IComm* comm, bool launchBar) {
  bool selected = false;
  if (CardBegin(ImGui::GetID(info._libusb_device), fg.Style(), selected, dim, 1)) {
    // Header
    ImGui::TextWrapped("%s", info.product.c_str());
    ImGui::Separator();
    auto device = Usbxch::FindConnection(info);
    if (device) {
      ImGui::PushFont(fg.Style().fonts.S);
      ImGui::TextColored(fg.Style().colors.True, "Connected");
      ImGui::PopFont();
    }
    ImGui::Text("%s", info.manufacturer.c_str());
    ImGui::Text("%s", info.serialNumber.c_str());
    ImGui::PushFont(fg.Style().fonts.S);
    ImGui::Text("%d:%d", info.vid, info.pid);
    ImGui::PopFont();
    if (!device) {
      float button_width  = 100.0f;
      float button_height = ImGui::GetFrameHeight();
      SetNextItemAlignment(button_width, button_height, AlignX::Center, AlignY::Bottom);
      if (ImGui::Button("Connect", ImVec2(button_width, button_height))) {
        {
          std::string error;
          error      = Connect(info);
          bool ne    = error.empty();
          auto color = ne ? fg.Style().colors.Success : fg.Style().colors.Error;
          auto text  = "USB CONNECTION : " + (ne ? "SUCCESS" : error);
          fg.SetStatus(color, text);
        };
      }
    } else {
      if (launchBar) {
        DrawLaunchBar(comm, [this, device]() { Disconnect(device); });
      }
    }
  }
  CardEnd();
}
void ConnectionPage::DrawTCPCard(const std::shared_ptr<TcpClient>& client, ImVec2 dim, bool launchBar = false) {
  std::string host;
  uint16_t    port;
  client->getAddress(host, port);
  auto address  = host + ":" + std::to_string(port);
  bool selected = false;
  if (CardBegin(ImGui::GetID(address.c_str()), fg.Style(), selected, dim, 1)) {
    ImGui::PushFont(fg.Style().fonts.N);
    ImGui::TextWrapped("%s", address.c_str());
    ImGui::PopFont();
    ImGui::Separator();
    ImGui::PushFont(fg.Style().fonts.S);
    ImGui::TextColored(fg.Style().colors.True, "Connected");
    ImGui::PopFont();
    if (launchBar) {
      DrawLaunchBar(client.get(), [this, client]() { Disconnect(client.get()); });
    }
  }
  CardEnd();
}
void ConnectionPage::ConnectionsList() {
  // Traverse over active Communication port connections
  //  USB traverse
  auto usb_devices     = Usbxch::Snapshot();
  auto tcp_connections = TcpClient::GetConnections();
  if (GridBegin("Connections", {.minItemWidth = 240})) {
    for (auto& [device, info] : usb_devices) {
      if (GridItem()) DrawUsbCard(info, ImVec2(0, card_height + 50), device, true);
    }
    for (const auto& client : tcp_connections) {
      if (GridItem()) DrawTCPCard(client, ImVec2(0, card_height + 50), true);
    }
    GridEnd();
  }
}
// --------------------------------------------------
// USB connection configuration
// --------------------------------------------------
void ConnectionPage::ConnectionSetup_Usb() {
  auto devices = Usbxch::GetDiscoveredDevices();
  if (ImGui::Button("Scan")) { devices = Scan(); }
  ImGui::Separator();
  if (GridBegin("UsbConnections", card_grid)) {
    for (auto& device : devices) {
      if (GridItem()) DrawUsbCard(device, ImVec2(0, card_height));
    }
    GridEnd();
  }
}
// --------------------------------------------------
// TCP connection configuration
// --------------------------------------------------
void ConnectionPage::ConnectionSetup_TCP() {
  ImGui::SetNextItemWidth(120);
  ImGui::InputText("IP Address", tcpAddress, sizeof(tcpAddress));
  ImGui::SetNextItemWidth(120);
  ImGui::InputInt("Port", &tcpPort);
  tcpPort = std::clamp(tcpPort, 1, 65535);
  if (ImGui::Button("Connect")) {
    std::string error;
    error      = Connect(tcpAddress, tcpPort);
    bool ne    = error.empty();
    auto color = ne ? fg.Style().colors.Success : fg.Style().colors.Error;
    auto text  = "TCP CONNECTION : " + (ne ? "SUCCESS" : error);
    fg.SetStatus(color, text);
  }
}
// --------------------------------------------------
// Connections page
// --------------------------------------------------
void ConnectionPage::Render() {
  // ---------- Connection setup ----------
  auto avail = ImGui::GetContentRegionAvail();
  ImGui::PushFont(fg.Style().fonts.H2);
  ImGui::Text("Connection Setup");
  ImGui::PopFont();
  auto size = ImVec2(0, avail.y * 0.4);
  if (ImGui::BeginTabBar("TransportTabs")) {
    if (ImGui::BeginTabItem("USB")) {
      type = Type::USB;
      ImGui::BeginChild("ConnectionSetup", size);
      ConnectionSetup_Usb();
      ImGui::EndChild();
      ImGui::EndTabItem();
    }
    if (ImGui::BeginTabItem("TCP")) {
      type = Type::TCP;
      ImGui::BeginChild("ConnectionSetup", size);
      ConnectionSetup_TCP();
      ImGui::EndChild();
      ImGui::EndTabItem();
    }
    ImGui::EndTabBar();
  }
  // ---------- Active connections ----------
  ImGui::PushFont(fg.Style().fonts.H2);
  ImGui::Text("Established Connections");
  ImGui::Separator();
  ImGui::PopFont();
  ImGui::BeginChild("ConnectionsList", ImVec2(0, 0));
  ConnectionsList();
  ImGui::EndChild();
}

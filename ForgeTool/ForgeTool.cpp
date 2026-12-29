#include "ForgeTool.h"
#include "Fdmc.h"
#include "Mcp.h"
#define BOTTOM_MENU_H 36
#define SIDE_MENU_W   48
#include <csignal>
namespace {
volatile std::sig_atomic_t stopping = 0;
}
int main(int argc, char** argv) {
  const bool headless = argc == 2 && std::string_view(argv[1]) == "--headless";
  if (headless && !std::getenv("FORGETOOL_MCP_TOKEN")) return 1;
  if (headless) {
    std::signal(SIGINT, [](int) { stopping = 1; });
    std::signal(SIGTERM, [](int) { stopping = 1; });
  }
  Usbxch::Init(10);
  TcpClient::Init();
  { ForgeTool app(headless); }
  Usbxch::DeInit();
  TcpClient::DeInit();
  return 0;
}
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <math.h>
ForgeTool::ForgeTool(bool headless) : connectionPage(*this) {
  schemas.SetPaths({FDMC_DIR "/../build/host/debug/Fdmc", FDMC_DIR, MIDDLEWARE_DIR "/Fdrpc", MIDDLEWARE_DIR "/Daq", MIDDLEWARE_DIR "/FdDev",
                    MIDDLEWARE_DIR "/generated", "/usr/include"});
  bootstrap  = std::async(std::launch::async, [this] { return schemas.Resolve("FdDev.desc"); }).share();
  fdmcSchema = std::async(std::launch::async, [this] {
                 try {
                   schemas.Resolve("Daq.proto");
                 } catch (const std::exception& e) { std::cerr << "DAQ schema: " << e.what() << '\n'; }
                 return schemas.Resolve("Fdmc.proto");
               }).share();
  if (!headless) {
    glfwSetErrorCallback(glfw_error_callback);
    if (!glfwInit()) return;
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#if defined(__APPLE__)
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif
    const char* glsl_version = "#version 150";
    window                   = glfwCreateWindow(displayWidth, displayHeight, "ForgeTool", nullptr, nullptr);
    if (!window) {
      glfwTerminate();
      return;
    }
    glfwMakeContextCurrent(window);
    glfwSwapInterval(1);
    IMGUI_CHECKVERSION();
    guiCtx                          = ImGui::CreateContext();
    pltCtx                          = ImPlot::CreateContext();
    ImGuiIO& io                     = ImGui::GetIO();
    io.ConfigFlags                 |= ImGuiConfigFlags_NavEnableKeyboard;
    io.ConfigFlags                 |= ImGuiConfigFlags_DockingEnable;
    io.ConfigFlags                 |= ImGuiConfigFlags_ViewportsEnable;
    io.ConfigViewportsNoAutoMerge   = true;
    io.ConfigViewportsNoDecoration  = false;
    style.ApplyGeometry();
    ImGuiStyle& imstyle = ImGui::GetStyle();
    glfwSetWindowSizeLimits(window, imstyle.WindowMinSize.x, imstyle.WindowMinSize.x, GLFW_DONT_CARE, GLFW_DONT_CARE);
    style.ApplyTheme();
    style.ApplyFonts();
    io.FontDefault = style.fonts.N;
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init(glsl_version);
  }
  pState      = cState;
  execRunning = true;
  execThread  = std::thread([this]() {
    while (true) {
      std::function<void()> task;
      {
        std::unique_lock lock(execMutex);
        execCv.wait(lock, [this]() { return !execQueue.empty() || !execRunning; });
        if (!execRunning && execQueue.empty()) break;
        task = std::move(execQueue.front());
        execQueue.pop();
      }
      if (task) {
        try {
          task();
        } catch (const std::exception& e) { std::cerr << "[GuiWindow] Task exception: " << e.what() << '\n'; }
      }
    }
  });
  Mcp mcp;
  if (auto* token = std::getenv("FORGETOOL_MCP_TOKEN")) {
    try {
      Register(mcp);
      mcp.Start(token);
    } catch (const std::exception& e) {
      if (headless) stopping = 1;
      std::cerr << "MCP unavailable: " << e.what() << '\n';
    }
  }
  while (headless ? !stopping : !glfwWindowShouldClose(window)) {
    PollDevices();
    for (auto& tool : launchables)
      if (!tool->ShouldClose()) tool->Poll();
    mcp.Poll();
    // Update cState from pState
    {
      std::lock_guard lock(stateMutex);
      cState = pState;
    }
    if (!headless) {
      glfwPollEvents();
      glfwMakeContextCurrent(window);
      ImGui_ImplOpenGL3_NewFrame();
      ImGui_ImplGlfw_NewFrame();
      ImGui::NewFrame();
      Render();
    }
    for (auto it = launchables.begin(); it != launchables.end();) {
      auto& r = *it;
      if (r->ShouldClose()) {
        auto id = operations.Begin("Launch", "stop", r->Resource());
        it      = launchables.erase(it);
        operations.Finish(id, "ok");
      } else {
        if (!headless) r->Render();
        ++it;
      }
    }
    if (headless) {
      std::this_thread::sleep_for(std::chrono::milliseconds(2));
      continue;
    }
    ImGui::Render();
    glfwGetFramebufferSize(window, &displayWidth, &displayHeight);
    glViewport(0, 0, displayWidth, displayHeight);
    glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    if (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
      GLFWwindow* backup_current_context = glfwGetCurrentContext();
      ImGui::UpdatePlatformWindows();
      ImGui::RenderPlatformWindowsDefault();
      glfwMakeContextCurrent(backup_current_context);
    }
    glfwSwapBuffers(window);
  }
}
ForgeTool::~ForgeTool() {
  // Cleanup
  {
    std::lock_guard lock(execMutex);
    execRunning = false;
  }
  execCv.notify_one();
  if (execThread.joinable()) execThread.join();
  launchables.clear();
  devices.clear();
  if (!window) return;
  ImGui_ImplOpenGL3_Shutdown();
  ImGui_ImplGlfw_Shutdown();
  ImPlot::DestroyContext();
  ImGui::DestroyContext();
  glfwDestroyWindow(window);
  glfwTerminate();
}
void ForgeTool::SetStatus(const ImVec4& statusCol, const std::string& statusTxt) {
  std::lock_guard lock(stateMutex);
  pState.statusTxt = statusTxt;
  pState.statusCol = statusCol;
}
void ForgeTool::Exec(std::function<void()> task) {
  {
    std::lock_guard lock(execMutex);
    if (!execRunning) return;
    execQueue.push(std::move(task));
  }
  execCv.notify_one();
}
void ForgeTool::Render() {
  ImGuiViewport* viewport = ImGui::GetMainViewport();
  ImGui::SetNextWindowViewport(viewport->ID);
  ImGui::SetNextWindowPos(viewport->WorkPos);
  ImGui::SetNextWindowSize(viewport->WorkSize);
  ImGui::Begin("ForgeDrive", nullptr,
               ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoCollapse | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar |
                   ImGuiWindowFlags_NoScrollWithMouse);
  mainFocused = glfwGetWindowAttrib(window, GLFW_FOCUSED) == GLFW_TRUE;
  DrawMenuBar();
  DrawSideMenu();
  ImGui::SameLine(0, 5);
  DrawMainPanel();
  DrawBottomMenu();
  ImGui::End();
}
const char* ForgeTool::PageName(MainPage page) {
  switch (page) {
  case MainPage::Connections: return "Connections";
  case MainPage::Devices: return "Devices";
  case MainPage::Settings: return "Settings";
  case MainPage::Launchables: return "Launchables";
  case MainPage::About: return "About";
  }
  return "Unknown";
}
void ForgeTool::DrawSideMenu() {
  const float padding = ImGui::GetStyle().WindowPadding.x;
  ImGui::SetCursorPosX(ImGui::GetCursorPosX() - padding);
  ImGui::BeginGroup();
  struct MenuItem {
    MainPage    page;
    const char* icon;
  };
  static constexpr MenuItem items[] = {{MainPage::Connections, ICON_FA_PLUG},
                                       {MainPage::Devices, ICON_FA_MICROCHIP},
                                       {MainPage::Settings, ICON_FA_GEAR},
                                       {MainPage::Launchables, ICON_FA_UP_RIGHT_FROM_SQUARE},
                                       {MainPage::About, ICON_FA_CIRCLE_INFO}};
  for (const auto& item : items) {
    bool selected = pState.currentPage == item.page;
    ImGui::PushID(static_cast<int>(item.page));
    ImGui::PushFont(style.fonts.IconM);
    ImGui::PushStyleVar(ImGuiStyleVar_SelectableTextAlign, ImVec2(0.5f, 0.5f));
    if (ImGui::Selectable(item.icon, selected, ImGuiSelectableFlags_None, ImVec2(SIDE_MENU_W + padding, 48.0f))) pState.currentPage = item.page;
    ImGui::PopFont();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", PageName(item.page));
    ImGui::PopStyleVar();
    ImGui::PopID();
  }
  ImGui::EndGroup();
}
void ForgeTool::DrawMenuBar() {
  if (ImGui::BeginMenuBar()) {
    // ---------- File ----------
    if (ImGui::BeginMenu("File")) { ImGui::EndMenu(); }
    // ---------- View ----------
    if (ImGui::BeginMenu("View")) { ImGui::EndMenu(); }
    // ---------- Tools ----------
    if (ImGui::BeginMenu("Tools")) { ImGui::EndMenu(); }
    // ---------- Right-side status ----------
    const float right_width = 180.0f;
    ImGui::SameLine(ImGui::GetWindowWidth() - right_width);
    ImGui::TextDisabled("ForgeTool");
    ImGui::EndMenuBar();
  }
}
void ForgeTool::DrawBottomMenu() {
  ImGui::BeginGroup();
  const auto& style   = ImGui::GetStyle();
  auto*       draw    = ImGui::GetWindowDrawList();
  const float padding = style.WindowPadding.x;
  const float height  = BOTTOM_MENU_H;
  // Extend background across the parent's full content width.
  ImVec2 min  = ImGui::GetCursorScreenPos();
  min.x      -= padding;
  ImVec2 max(min.x + ImGui::GetWindowWidth(), min.y + height);
  draw->AddRectFilled(min, max, ImGui::GetColorU32(Style().colors.Secondary));
  // Position content inside the bottom menu.
  const float textHeight = ImGui::GetTextLineHeight();
  const float y          = (height - textHeight) * 0.5f;
  ImGui::SetCursorPos(ImVec2(padding + 10, ImGui::GetCursorPosY() + y));
  auto pos = ImGui::GetCursorScreenPos();
  draw->AddCircleFilled(ImVec2(pos.x + 5, pos.y + textHeight * 0.5f), 4.0f, ImGui::GetColorU32(cState.statusCol));
  ImGui::SetCursorPosX(ImGui::GetCursorPosX() + 16);
  ImGui::PushFont(Style().fonts.S);
  ImGui::TextUnformatted(cState.statusTxt.c_str());
  ImGui::PopFont();
  ImGui::EndGroup();
}
void ForgeTool::DrawMainPanel() {
  float height = ImGui::GetContentRegionAvail().y;
  ImGui::PushStyleColor(ImGuiCol_ChildBg, ImRGB(0, 0, 0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_ChildRounding, 0);
  ImGui::BeginChild("MainPanel", ImVec2(0, height - BOTTOM_MENU_H), ImGuiChildFlags_Borders, ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoBackground);
  ImGui::PopStyleColor();
  ImGui::PopStyleVar();
  switch (cState.currentPage) {
  case MainPage::Connections: connectionPage.Render(); break;
  case MainPage::Devices: DrawDevices(); break;
  case MainPage::Settings: break;
  case MainPage::Launchables: launchablePage.Render(); break;
  case MainPage::About: break;
  }
  ImGui::EndChild();
}
void Launchable::Render() {
  ImGui::SetNextWindowSize(ImVec2(1440, 900), ImGuiCond_FirstUseEver);
  visible      = ImGui::Begin(windowName.c_str(), &open,
                              ImGuiWindowFlags_NoDocking | ImGuiWindowFlags_MenuBar | ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoCollapse |
                                  ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoScrollbar | ImGuiWindowFlags_NoScrollWithMouse);
  viewport     = ImGui::GetWindowViewport();
  auto* native = static_cast<GLFWwindow*>(viewport->PlatformHandle);
  focused      = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows) && native && glfwGetWindowAttrib(native, GLFW_FOCUSED);
  if (native && glfwGetWindowAttrib(native, GLFW_ICONIFIED)) visible = false;
  if (visible && native) {
    ImGuiStyle& imstyle = ImGui::GetStyle();
    glfwSetWindowSizeLimits(native, imstyle.WindowMinSize.x, imstyle.WindowMinSize.y, GLFW_DONT_CARE, GLFW_DONT_CARE);
  }
  if (open) RenderImpl();
  ImGui::End();
}

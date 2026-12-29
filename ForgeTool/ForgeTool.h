#pragma once
#include "FdrpcSession.h"
#include "Style.h"
class Mcp;
class LaunchFdmc;
class FdrpcTool;
class FdrpcConnection;
#include "TcpClient.h"
#include "Usbxch.h"
#include <GLFW/glfw3.h>
#include <assert.h>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <functional>
#include <queue>
#include <string>
#include <string_view>
#include <thread>
// Callback to handle GLFW errors
static inline void glfw_error_callback(int error, const char* description) { std::cerr << "GLFW Error " << error << ": " << description << std::endl; }
class ForgeTool;
class ConnectionPage;
class Launchable;
class ConnectionPage {
public:
  enum class Type { USB, TCP, END };
  const char* typeName[(unsigned int)Type::END] = {"USB", "TCP"};
  Type        type                              = Type::USB;
  char        tcpAddress[64]                    = "127.0.0.1";
  int         tcpPort                           = 5001;
  ForgeTool&  fg;
  ConnectionPage(ForgeTool& fg_) : fg(fg_) {};
  void                                        DrawLaunchBar(IComm* comm, std::function<void()> disconnect);
  void                                        DrawUsbCard(const UsbDeviceInfo& info, ImVec2 dim, IComm* comm = nullptr, bool launchBar = false);
  void                                        DrawTCPCard(const std::shared_ptr<TcpClient>& client, ImVec2 dim, bool launchBar);
  void                                        ConnectionsList();
  void                                        ConnectionSetup_Usb();
  void                                        ConnectionSetup_TCP();
  const std::vector<UsbDeviceInfo>&           Scan();
  static std::string                          UsbId(const UsbDeviceInfo& info);
  std::string                                 Connect(const UsbDeviceInfo& info);
  std::string                                 Connect(std::string address, int port);
  void                                        Disconnect(IComm* comm);
  std::vector<std::pair<std::string, IComm*>> Connections() const;
  void                                        Register(Mcp& mcp);
  void                                        Render();
};
struct LaunchablePage {
  void Render();
};
class ForgeTool {
private:
  enum class MainPage { Connections, Devices, Settings, Launchables, About };
  static const char* PageName(MainPage page);
  bool               mainFocused = false;
  struct State {
    std::string statusTxt;
    ImVec4      statusCol;
    MainPage    currentPage = MainPage::Connections;
  };
  FdrpcRegistry                             schemas;
  std::shared_future<FdrpcRegistry::Handle> bootstrap;
  std::shared_future<FdrpcRegistry::Handle> fdmcSchema;
  unsigned long long                        nextSession{};
  struct Device {
    std::shared_ptr<FdrpcConnection> connection;
    std::shared_ptr<FdrpcTool>       inspector;
    std::string                      resource;
    unsigned long long               session;
  };
  std::map<IComm*, Device>                 devices;
  void                                     PollDevices();
  void                                     DrawDevices();
  State                                    pState; // Pending state
  State                                    cState; // Current populated state
  std::mutex                               stateMutex;
  LaunchablePage                           launchablePage;
  ConnectionPage                           connectionPage;
  std::vector<std::unique_ptr<Launchable>> launchables;
  ImGuiContext*                            guiCtx;
  ImPlotContext*                           pltCtx;
  GLFWwindow*                              window = nullptr;
  ForgeStyle                               style;
  int                                      displayWidth  = 1200;
  int                                      displayHeight = 720;
  void                                     Render();
  void                                     DrawSideMenu();
  void                                     DrawMenuBar();
  void                                     DrawBottomMenu();
  void                                     DrawMainPanel();
  bool                                     execRunning = false;
  std::mutex                               execMutex;
  std::thread                              execThread;
  std::condition_variable                  execCv;
  std::queue<std::function<void()>>        execQueue;
public:
  Operations  operations;
  void        RegisterHistory(Mcp& mcp);
  void        RegisterRpc(Mcp& mcp);
  void        RegisterLaunch(Mcp& mcp);
  void        RegisterState(Mcp& mcp);
  void        LoadSchema(IComm* comm, std::string path);
  void        DrawDevice(IComm* comm);
  Device*     FindDevice(IComm* comm);
  LaunchFdmc* FindTool(const std::string& id);
  void        Register(Mcp& mcp);
  LaunchFdmc& Start(IComm* comm);
  void        Stop(LaunchFdmc& tool);
  explicit ForgeTool(bool headless = false);
  ~ForgeTool();
  const ForgeStyle&                          Style() const { return style; }
  void                                       SetStatus(const ImVec4& statusCol, const std::string& statusTxt);
  void                                       Exec(std::function<void()> task);
  template <typename T, typename... Args> T& Launch(Args&&... args) {
    auto instance = std::make_unique<T>(*this, std::forward<Args>(args)...);
    T&   ref      = *instance;
    launchables.push_back(std::move(instance));
    return ref;
  }
};
class Launchable {
protected:
  ForgeTool&        fg;
  const std::string windowName;
  const std::string resource;
  bool              open    = true;
  bool              visible = false;
  bool              focused = false;
  ImGuiViewport*    viewport;
public:
  Launchable(ForgeTool& fg_, std::string launchableName_, std::string name_)
      : fg(fg_), windowName(launchableName_ + ":" + name_ + "##" + name_), resource(std::move(name_)) {}
  virtual ~Launchable()           = default;
  virtual void       RenderImpl() = 0;
  virtual void       Poll() {}
  void               Close() { open = false; }
  void               Render();
  bool               ShouldClose() const { return !open; }
  const std::string& Resource() const { return resource; }
  std::string_view   Title() const { return std::string_view(windowName).substr(0, windowName.rfind("##")); }
  bool               Visible() const { return visible; }
  bool               Focused() const { return focused; }
  const std::string& getWindowName() { return windowName; }
  const ForgeStyle&  Style() const { return fg.Style(); }
  void               Exec(std::function<void()> task) { return fg.Exec(task); }
};
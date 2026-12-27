#include "platform.h"
#include "FreeRTOS.h"
#include "Style.h"
#include "SilGui.h"
#include "SilScope.h"
#include "task.h"
#include <GLFW/glfw3.h>
#include <chrono>
#include <imgui.h>
#include <imgui_impl_glfw.h>
#include <imgui_impl_opengl3.h>
#include <implot.h>
#include <iostream>
#include <math.h>
#include <stdlib.h>
#include <thread>
#define GL_SILENCE_DEPRECATION
#if defined(IMGUI_IMPL_OPENGL_ES2)
#include <GLES2/gl2.h>
#endif
static inline int display_w = 1000;
static inline int display_h = 1000;
GLFWwindow*       window;
// Callback to handle GLFW errors
static inline void glfw_error_callback(int error, const char* description) { std::cerr << "GLFW Error " << error << ": " << description << std::endl; }
void gui_init() {
  glfwSetErrorCallback(glfw_error_callback);
  if (!glfwInit()) {
    std::cerr << "Failed to initialize GLFW\n";
    return;
  }
  glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
  glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 2);
  glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
#if defined(__APPLE__)
  glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GL_TRUE);
#endif
  const char* glsl_version = "#version 150";
  window = glfwCreateWindow(display_w, display_h, "ForgeDriveMC", nullptr, nullptr);
  if (!window) {
    std::cerr << "Failed to create GLFW window\n";
    glfwTerminate();
    return;
  }
  glfwMakeContextCurrent(window);
  glfwSwapInterval(1);
  IMGUI_CHECKVERSION();
  ImGui::CreateContext();
  ImPlot::CreateContext();
  ImGuiIO& io = ImGui::GetIO();
  io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_ViewportsEnable;
  io.ConfigViewportsNoAutoMerge = true;
  io.ConfigViewportsNoDecoration = false;

  ForgeStyle style;
  style.ApplyGeometry();
  const auto minimum = ImGui::GetStyle().WindowMinSize;
  glfwSetWindowSizeLimits(window, minimum.x, minimum.x, GLFW_DONT_CARE, GLFW_DONT_CARE);
  style.ApplyTheme();
  style.ApplyFonts();
  io.FontDefault = style.fonts.N;

  SilGuiInit();
  // Initialize backends
  ImGui_ImplGlfw_InitForOpenGL(window, true);
  ImGui_ImplOpenGL3_Init(glsl_version);
}
void gui_deinit() {
  // Cleanup
  ImGui_ImplOpenGL3_Shutdown();
  ImGui_ImplGlfw_Shutdown();
  ImPlot::DestroyContext();
  ImGui::DestroyContext();
  glfwDestroyWindow(window);
  glfwTerminate();
}
static void gui_loop() {
  while (!glfwWindowShouldClose(window)) {
    // Main loop
    glfwPollEvents();
    glfwMakeContextCurrent(window);
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
    glfwGetFramebufferSize(window, &display_w, &display_h);
    SilGuiRender();
    ImGui::Render();
    glViewport(0, 0, display_w, display_h);
    glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
    if (ImGui::GetIO().ConfigFlags & ImGuiConfigFlags_ViewportsEnable) {
      GLFWwindow* previous = glfwGetCurrentContext();
      ImGui::UpdatePlatformWindows();
      ImGui::RenderPlatformWindowsDefault();
      glfwMakeContextCurrent(previous);
    }
    glfwSwapBuffers(window);
  }
  SilGuiShutdown();
  gui_deinit();
}
void platform_init() { gui_init(); }
void platform_run() {
  if (!window) return;
  std::thread scheduler_thread([] { vTaskStartScheduler(); });
  std::jthread publisher([](std::stop_token stop) {
    while (!stop.stop_requested()) {
      silScope.plot.Publish();
      std::this_thread::sleep_for(std::chrono::milliseconds(16));
    }
  });
  gui_loop();
  publisher.request_stop();
  publisher.join();
  vTaskEndScheduler();
  scheduler_thread.join();
}

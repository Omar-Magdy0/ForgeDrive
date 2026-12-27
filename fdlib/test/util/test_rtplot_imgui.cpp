#include "util/rtplot/RtPlotImGui.h"
#include <catch2/catch_test_macros.hpp>
#include <implot.h>
using namespace RtPlot;
namespace {
struct Context {
  Context() {
    ImGui::CreateContext();
    ImPlot::CreateContext();
    auto& io       = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.DisplaySize = {1200, 900};
    unsigned char* pixels;
    int            width, height;
    io.Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
  }
  ~Context() {
    ImPlot::DestroyContext();
    ImGui::DestroyContext();
  }
  void Draw(Scope& scope, Scope* other = nullptr) {
    ImGui::NewFrame();
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize({1200, 900});
    ImGui::Begin("Test", nullptr, ImGuiWindowFlags_NoTitleBar);
    scope.Draw({1000, 360});
    if (other) other->Draw({1000, 300});
    ImGui::End();
    ImGui::Render();
  }
};
} // namespace
TEST_CASE("Scopes retain independent frames and propagate linked navigation") {
  Context context;
  Plot    plot({{"voltage", "V", 32}, {"current", "A", 32}});
  Plot    other({{"voltage", "V", 32}});
  Scope   scope(plot, 2);
  Scope   second(other);
  scope.SetLayout(Layout::SideBySide);
  scope.SetTime(1, {0, 50});
  scope.SetVertical(0, 0, {-10, 10});
  scope.SetVertical(1, 0, {-20, 20});
  plot.Push(0, {10, 1});
  plot.Push(1, {20, 2});
  other.Push(0, {100, 4});
  REQUIRE(plot.Publish());
  REQUIRE(other.Publish());
  context.Draw(scope, &second);
  CHECK(scope.GetTime(0).max == 50);
  CHECK_FALSE(scope.Following(1));
  CHECK(scope.GetVertical(0, 0).max == 10);
  CHECK(scope.GetVertical(1, 0).max == 20);
  CHECK(second.Snapshot().endUs == 100);
  scope.SetRunning(false);
  plot.Push(0, {40, 3});
  REQUIRE(plot.Publish());
  context.Draw(scope);
  CHECK(scope.Snapshot().endUs == 20);
  scope.SetLinked(false);
  scope.SetFollow(1, true);
  scope.SetRunning(true);
  context.Draw(scope);
  CHECK(scope.Snapshot().endUs == 40);
  CHECK(scope.GetTime(0).max == 50);
  CHECK(scope.GetTime(1).max == 40);
  scope.SetLinked(true);
  CHECK(scope.GetTime(1).max == 50);
  scope.SetFollow(0, true);
  context.Draw(scope);
  CHECK(scope.GetTime(1).max == 40);
}
TEST_CASE("ImPlot wheel navigation disables follow for linked panels") {
  Context context;
  Plot    plot({{"a", "V", 32}, {"b", "A", 32}});
  Scope   scope(plot, 2);
  plot.Push(0, {100, 1});
  plot.Push(1, {100, 2});
  REQUIRE(plot.Publish());
  auto& io = ImGui::GetIO();
  io.AddMousePosEvent(450, 180);
  context.Draw(scope);
  context.Draw(scope);
  CHECK(scope.Following(0));
  const auto initial = scope.GetTime(0);
  io.AddMouseWheelEvent(0, 1);
  context.Draw(scope);
  CHECK_FALSE(scope.Following(0));
  CHECK(scope.GetTime(0).min > initial.min);
  CHECK(scope.GetTime(1).max == scope.GetTime(0).max);
  scope.SetFollow(1, true);
  CHECK(scope.GetTime(0).max == 100);
  CHECK(scope.Following(0));
}
TEST_CASE("ImPlot drag pans linked panels and leaves unlinked peers fixed") {
  Context context;
  Plot    plot({{"a", "V", 8}, {"b", "A", 8}});
  Scope   scope(plot, 2);
  auto&   io = ImGui::GetIO();
  io.AddMousePosEvent(450, 180);
  context.Draw(scope);
  context.Draw(scope);
  const auto initial = scope.GetTime(0);
  io.AddMouseButtonEvent(0, true);
  context.Draw(scope);
  io.AddMousePosEvent(520, 180);
  context.Draw(scope);
  io.AddMouseButtonEvent(0, false);
  context.Draw(scope);
  CHECK(scope.GetTime(0).min < initial.min);
  CHECK(scope.GetTime(1).min == scope.GetTime(0).min);
  CHECK_FALSE(scope.Following(1));
  scope.SetLinked(false);
  const auto fixed = scope.GetTime(1);
  io.AddMouseWheelEvent(0, 1);
  context.Draw(scope);
  CHECK(scope.GetTime(0).min > fixed.min);
  CHECK(scope.GetTime(1).min == fixed.min);
}
TEST_CASE("Scopes autoscale overlaid signals on independent axes") {
  Context context;
  Plot    plot({{"a", "V", 8}, {"b", "A", 8}});
  Scope   scope(plot);
  auto    channel = scope.GetChannel(1);
  channel.axis    = 1;
  scope.SetChannel(1, channel);
  plot.Push(0, {0, -2});
  plot.Push(0, {1, 5});
  plot.Push(1, {0, 100});
  plot.Push(1, {1, 400});
  REQUIRE(plot.Publish());
  context.Draw(scope);
  CHECK(scope.GetVertical(0, 0).min <= -2);
  CHECK(scope.GetVertical(0, 0).max >= 5);
  CHECK(scope.GetVertical(0, 0).max < 100);
  CHECK(scope.GetVertical(0, 1).min >= 5);
  CHECK(scope.GetVertical(0, 1).max >= 400);
  scope.SetVertical(0, 0, {-1, 1});
  context.Draw(scope);
  CHECK(scope.GetVertical(0, 0).max == 1);
  scope.Autoscale();
  context.Draw(scope);
  CHECK(scope.GetVertical(0, 0).max >= 5);
  channel.visible = false;
  scope.SetChannel(1, channel);
  context.Draw(scope);
  CHECK_FALSE(scope.GetChannel(1).visible);
}

#include "util/rtplot/RtPlotImGui.h"
#include <catch2/catch_test_macros.hpp>
#include <filesystem>
#include <fstream>
#include <imgui_internal.h>
#include <implot.h>
#include <implot_internal.h>
#ifdef FD_RTPLOT_HDF
#include <H5Cpp.h>
#endif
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
  void Draw(Scope& scope, Scope* other = nullptr, const char* popup = nullptr, std::string* log = nullptr) {
    ImGui::NewFrame();
    ImGui::SetNextWindowPos({0, 0});
    ImGui::SetNextWindowSize({1200, 900});
    ImGui::Begin("Test", nullptr, ImGuiWindowFlags_NoTitleBar);
    if (popup) {
      ImGui::PushID(&scope);
      ImGui::OpenPopup(popup);
      ImGui::PopID();
    }
    if (log) ImGui::LogToBuffer();
    scope.Draw({1000, 360});
    if (other) other->Draw({1000, 300});
    if (log) {
      *log = ImGui::GetCurrentContext()->LogBuffer.c_str();
      ImGui::LogFinish();
    }
    ImGui::End();
    ImGui::Render();
  }
};
} // namespace
TEST_CASE("Scopes open settings without moving the plot") {
  Context context;
  Plot    plot({{"voltage", "V", 32}});
  Scope   scope(plot);
  context.Draw(scope);
  const auto* panel  = ImPlot::GetCurrentContext()->Plots.GetByIndex(0);
  const auto  bounds = panel->FrameRect;
  for (const char* name : {"Layout", "Signals", "Trigger"}) {
    context.Draw(scope, nullptr, name);
    context.Draw(scope);
    CHECK(ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopup));
    CHECK(panel->FrameRect.Min.y == bounds.Min.y);
    CHECK(panel->FrameRect.Max.y == bounds.Max.y);
  }
}
TEST_CASE("Scopes anchor the live range and preserve paused snapshots") {
  Context    context;
  Plot       plot({{"voltage", "V", 32}, {"current", "A", 32}});
  Plot       other({{"voltage", "V", 32}});
  Scope      scope(plot, 2);
  Scope      second(other);
  const auto column = scope.AddColumn();
  scope.MovePlot(1, column, 0);
  scope.SetVertical(0, 0, {-10, 10});
  scope.SetVertical(1, 0, {-20, 20});
  plot.Push(0, {10, 1});
  plot.Push(1, {20, 2});
  other.Push(0, {100, 4});
  REQUIRE(plot.Publish());
  REQUIRE(other.Publish());
  context.Draw(scope, &second);
  CHECK(scope.VisibleRange(0).max == 20);
  CHECK(scope.GetVertical(0, 0).max == 10);
  CHECK(scope.GetVertical(1, 0).max == 20);
  CHECK(second.Snapshot().endUs == 100);
  scope.SetRunning(false);
  plot.Push(0, {40, 3});
  REQUIRE(plot.Publish());
  context.Draw(scope);
  CHECK(scope.Snapshot().endUs == 20);
  scope.SetLinked(false);
  scope.SetRunning(true);
  context.Draw(scope);
  CHECK(scope.Snapshot().endUs == 40);
  CHECK(scope.VisibleRange(0).max == 40);
  CHECK(scope.VisibleRange(1).max == 40);
}
TEST_CASE("ImPlot wheel zoom preserves live anchor and origin through wrap") {
  Context context;
  Plot    plot({{"a", "V", 4}, {"b", "A", 4}});
  Scope   scope(plot, 2);
  plot.Push(0, {100, 1});
  plot.Push(1, {100, 2});
  REQUIRE(plot.Publish());
  auto& io = ImGui::GetIO();
  io.AddMousePosEvent(450, 180);
  context.Draw(scope);
  context.Draw(scope);
  const auto initial = scope.VisibleRange(0);
  io.AddMouseWheelEvent(0, 1);
  context.Draw(scope);
  const auto zoom = scope.VisibleRange(0);
  CHECK(zoom.min > initial.min);
  CHECK(zoom.max == 100);
  CHECK(scope.VisibleRange(1).min == zoom.min);
  for (int i = 0; i < 10; ++i) {
    context.Draw(scope);
    CHECK(scope.VisibleRange(0).min == zoom.min);
    CHECK(scope.VisibleRange(0).max == zoom.max);
  }
  const auto& axis = ImPlot::GetCurrentContext()->Plots.GetByIndex(0)->XAxis(0);
  CHECK(axis.Range.Min == (zoom.min - 100) / 1000);
  CHECK(axis.Range.Max == 0);
  io.AddMouseButtonEvent(0, true);
  context.Draw(scope);
  io.AddMousePosEvent(520, 180);
  context.Draw(scope);
  io.AddMouseButtonEvent(0, false);
  context.Draw(scope);
  CHECK(scope.Running());
  CHECK(scope.VisibleRange(0).min == zoom.min);
  CHECK(scope.VisibleRange(0).max == zoom.max);
  for (int i = 1; i < 10; ++i) plot.Push(0, {100 + i * 5000, double(i)});
  REQUIRE(plot.Publish());
  context.Draw(scope);
  CHECK(scope.Snapshot().originUs == 100);
  CHECK(scope.Snapshot().beginUs == 100);
  REQUIRE(scope.Snapshot().traces[0].size() == 4);
  CHECK(scope.Snapshot().traces[0].front().timeUs == 30100);
  CHECK(scope.Snapshot().traces[0].back().timeUs == 45100);
  CHECK(scope.Snapshot().traces[1].front().timeUs == 100);
  CHECK(axis.Range.Max == 45);
  CHECK(scope.VisibleRange(0).max == 45100);
  CHECK(scope.VisibleRange(0).max - scope.VisibleRange(0).min == zoom.max - zoom.min);
  scope.SetLinked(false);
  io.AddMousePosEvent(520, 235);
  context.Draw(scope);
  io.AddMouseWheelEvent(0, 1);
  context.Draw(scope);
  CHECK(scope.VisibleRange(0).min > scope.VisibleRange(1).min);
  scope.SetRunning(false);
  scope.SetLinked(true);
  scope.SetRunning(true);
  CHECK(scope.VisibleRange(0).min == scope.VisibleRange(1).min);
}
TEST_CASE("ImPlot measures elapsed time from acquisition start and trigger crossings") {
  Context  context;
  Plot     plot({{"a", "V", 32}});
  Settings settings;
  settings.mode   = Mode::Normal;
  settings.preUs  = 10000;
  settings.postUs = 40000;
  Scope scope(plot, 1, settings);
  for (Time crossing : {1010000, 2050000}) {
    REQUIRE(plot.Push(0, {crossing - 10000, -1}));
    REQUIRE(plot.Push(0, {crossing, 1}));
    REQUIRE(plot.Push(0, {crossing + 40000, 2}));
    REQUIRE(plot.Publish());
    context.Draw(scope);
    const auto& axis = ImPlot::GetCurrentContext()->Plots.GetByIndex(0)->XAxis(0);
    CHECK(axis.Range.Min == -10);
    CHECK(axis.Range.Max == 40);
    CHECK(scope.Snapshot().triggerUs == crossing);
    CHECK(scope.VisibleRange(0).min == crossing - 10000);
    CHECK(scope.VisibleRange(0).max == crossing + 40000);
  }
  scope.SetTrigger({});
  for (Time timestamp : {2150000, 2250000}) {
    REQUIRE(plot.Push(0, {timestamp, 1}));
    REQUIRE(plot.Publish());
    context.Draw(scope);
    const auto& axis = ImPlot::GetCurrentContext()->Plots.GetByIndex(0)->XAxis(0);
    const double elapsed = (timestamp - 1000000) / 1000.0;
    CHECK(axis.Range.Min == elapsed - 50);
    CHECK(axis.Range.Max == elapsed);
    CHECK(scope.VisibleRange(0).max == timestamp);
  }
}
TEST_CASE("Scopes share the bottom time axis and retain zoom across new triggers") {
  Context  context;
  Plot     plot({{"a", "V", 32}, {"b", "A", 32}}, Delivery::Shared);
  Settings settings;
  settings.mode   = Mode::Normal;
  settings.preUs  = 10000;
  settings.postUs = 40000;
  Scope      scope(plot, 2, settings);
  const auto capture = [&](Time crossing) {
    const double low[]  = {-1, 20};
    const double high[] = {1, 100};
    REQUIRE(plot.PushRow(crossing - 10000, low, 2));
    REQUIRE(plot.PushRow(crossing, high, 2));
    REQUIRE(plot.PushRow(crossing + 40000, high, 2));
    REQUIRE(plot.Publish());
    context.Draw(scope);
  };
  capture(100000);
  context.Draw(scope);
  const auto& top    = ImPlot::GetCurrentContext()->Plots.GetByIndex(0);
  const auto& bottom = ImPlot::GetCurrentContext()->Plots.GetByIndex(1);
  CHECK_FALSE(top->XAxis(0).HasLabel());
  CHECK_FALSE(top->XAxis(0).HasTickLabels());
  CHECK(bottom->XAxis(0).HasLabel());
  CHECK(bottom->XAxis(0).HasTickLabels());
  CHECK(top->PlotRect.Min.x == bottom->PlotRect.Min.x);
  CHECK(top->PlotRect.Max.x == bottom->PlotRect.Max.x);
  scope.SetSpan(1, 10000);
  CHECK(scope.VisibleRange(0).min == 95000);
  CHECK(scope.VisibleRange(1).max == 105000);
  const auto layout = std::filesystem::temp_directory_path() / "rtplot-trigger-span.json";
  REQUIRE(scope.SaveLayout(layout.string()));
  scope.ResetLimits();
  REQUIRE(scope.LoadLayout(layout.string()));
  std::filesystem::remove(layout);
  CHECK(scope.VisibleRange(0).min == 95000);
  CHECK(scope.VisibleRange(1).max == 105000);
  capture(200000);
  CHECK(scope.VisibleRange(0).min == 195000);
  CHECK(scope.VisibleRange(1).max == 205000);
  CHECK(top->XAxis(0).Range.Min == -5);
  CHECK(bottom->XAxis(0).Range.Max == 5);
  scope.SetLinked(false);
  scope.SetSpan(0, 20000);
  context.Draw(scope);
  CHECK(top->XAxis(0).HasTickLabels());
  CHECK(scope.VisibleRange(0).min == 190000);
  CHECK(scope.VisibleRange(1).min == 195000);
  scope.ResetLimits();
  CHECK(scope.VisibleRange(1).max == 240000);
  scope.SetTrigger({});
  scope.SetSpan(0, 4000);
  REQUIRE(plot.PushRow(300000, std::array<double, 2>{1, 2}.data(), 2));
  REQUIRE(plot.Publish());
  context.Draw(scope);
  CHECK(scope.VisibleRange(0).min == 296000);
  CHECK(scope.VisibleRange(0).max == 300000);
}
TEST_CASE("ImPlot drag pans paused and held captures") {
  Context  context;
  Plot     plot({{"a", "V", 16}});
  Settings settings;
  settings.mode  = Mode::Single;
  settings.preUs = settings.postUs = 500;
  Scope scope(plot, 1, settings);
  plot.Push(0, {100, -1});
  plot.Push(0, {600, 1});
  plot.Push(0, {1100, 1});
  REQUIRE(plot.Publish());
  auto& io = ImGui::GetIO();
  io.AddMousePosEvent(450, 200);
  context.Draw(scope);
  context.Draw(scope);
  REQUIRE(scope.Snapshot().triggerUs == 600);
  io.AddMouseWheelEvent(0, 1);
  context.Draw(scope);
  const auto zoom = scope.VisibleRange(0);
  CHECK(zoom.min > 100);
  CHECK(zoom.max < 1100);
  io.AddMouseButtonEvent(0, true);
  context.Draw(scope);
  io.AddMousePosEvent(480, 200);
  context.Draw(scope);
  io.AddMouseButtonEvent(0, false);
  context.Draw(scope);
  CHECK(scope.VisibleRange(0).min < zoom.min);
  plot.Push(0, {1200, 1});
  CHECK_FALSE(plot.Publish());
  context.Draw(scope);
  CHECK(scope.Snapshot().endUs == 1100);
  scope.SetTrigger({});
  REQUIRE(plot.Publish());
  context.Draw(scope);
  CHECK(scope.VisibleRange(0).max == 1200);
}
TEST_CASE("Paused history pans without changing the live duration or consuming new frames") {
  Context context;
  Plot plot({{"a", "V", 8}});
  Scope scope(plot);
  for (int i = 0; i < 8; ++i) REQUIRE(plot.Push(0, {1000 + i * 1000, double(i)}));
  REQUIRE(plot.Publish());
  scope.SetSpan(0, 2000);
  auto& io = ImGui::GetIO();
  io.AddMousePosEvent(450, 200);
  context.Draw(scope);
  scope.SetRunning(false);
  context.Draw(scope);
  io.AddMouseButtonEvent(0, true);
  context.Draw(scope);
  io.AddMousePosEvent(550, 200);
  context.Draw(scope);
  io.AddMouseButtonEvent(0, false);
  context.Draw(scope);
  const auto held = scope.VisibleRange(0);
  CHECK(held.max < 8000);
  CHECK(held.min >= 1000);
  REQUIRE(plot.Push(0, {9000, 8}));
  REQUIRE(plot.Publish());
  context.Draw(scope);
  CHECK(scope.VisibleRange(0).max == held.max);
  CHECK(scope.Snapshot().endUs == 8000);
  scope.SetRunning(true);
  context.Draw(scope);
  CHECK(scope.VisibleRange(0).min == 7000);
  CHECK(scope.VisibleRange(0).max == 9000);
  plot.Reset();
  scope.Clear();
  REQUIRE(plot.Push(0, {10, 1}));
  REQUIRE(plot.Publish());
  context.Draw(scope);
  CHECK(scope.Snapshot().originUs == 10);
  CHECK(scope.VisibleRange(0).max == 10);
}

#ifdef FD_RTPLOT_HDF
TEST_CASE("Continuous HDF5 recording includes every row during zoom, pause and wrap") {
  Context context;
  Plot plot({{"a", "V", 4}});
  Recording recording(plot);
  Settings settings;
  settings.decimation = 2;
  Scope scope(recording, 1, settings);
  const auto path = std::filesystem::temp_directory_path() /
                    ("rtplot-navigation-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".h5");
  REQUIRE(recording.Start(path.string(), {true}));
  for (int i = 0; i < 12; ++i) {
    REQUIRE(plot.Push(0, {100 + i * 1000, double(i)}));
    REQUIRE(plot.Publish());
    if (i == 2) scope.SetSpan(0, 1500);
    if (i == 4) scope.SetRunning(false);
    if (i == 10) scope.SetRunning(true);
    context.Draw(scope);
  }
  REQUIRE(recording.Stop());
  CHECK(recording.Dropped() == 0);
  CHECK(scope.Snapshot().endUs == 11100);
  REQUIRE(scope.Snapshot().traces[0].size() == 4);
  {
    H5::H5File file(path.string(), H5F_ACC_RDONLY);
    auto times = file.openDataSet("groups/channel_0/time_ns");
    auto values = file.openDataSet("groups/channel_0/signals/signal_0");
    REQUIRE(times.getSpace().getSimpleExtentNpoints() == 12);
    REQUIRE(values.getSpace().getSimpleExtentNpoints() == 12);
    std::int64_t timestamps[12];
    double samples[12];
    times.read(timestamps, H5::PredType::NATIVE_INT64);
    values.read(samples, H5::PredType::NATIVE_DOUBLE);
    for (int i = 0; i < 12; ++i) {
      CHECK(timestamps[i] == (100 + i * 1000) * 1000);
      CHECK(samples[i] == i);
    }
  }
  std::filesystem::remove(path);
}
#endif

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
TEST_CASE("Scopes persist ordered columns and stable signal keys transactionally") {
  const auto file  = std::filesystem::temp_directory_path() / "rtplot-workspace-test.json";
  const auto saved = file.string() + ".roundtrip";
  const auto read  = [](const std::string& path) {
    std::ifstream input(path);
    return std::string(std::istreambuf_iterator<char>(input), {});
  };
  Plot       plot({{"Voltage", "V", 16, true, "voltage"}, {"Current", "A", 16, true, "current"}});
  Scope      scope(plot, 2);
  const auto column = scope.AddColumn();
  const auto extra  = scope.AddPlot(column);
  scope.MovePlot(1, column, 0);
  scope.SetTitle(1, "Motor current");
  scope.SetVertical(1, 1, {-4, 7});
  scope.SetLinked(false);
  auto channel  = scope.GetChannel(1);
  channel.panel = 1;
  channel.axis  = 1;
  channel.color = {0.1f, 0.2f, 0.3f, 1};
  scope.SetChannel(1, channel);
  Settings settings;
  settings.mode       = Mode::Normal;
  settings.source     = 1;
  settings.edge       = Edge::Falling;
  settings.level      = 1.5;
  settings.hysteresis = 0.2;
  settings.decimation = 3;
  settings.holdoffUs  = 50;
  scope.SetTrigger(settings);
  REQUIRE(scope.SaveLayout(file.string()));
  const auto original = read(file.string());
  CHECK(original.find("Motor current") != std::string::npos);
  CHECK(original.find("durationUs") != std::string::npos);
  CHECK(original.find("follow") == std::string::npos);
  CHECK(original.find("beginUs") == std::string::npos);
  CHECK(original.find("endUs") == std::string::npos);
  Plot  reduced({{"Renamed", "V", 16, true, "voltage"}});
  Scope missing(reduced);
  REQUIRE(missing.LoadLayout(file.string()));
  CHECK(missing.Trigger().mode == Mode::Free);
  REQUIRE(missing.SaveLayout(saved));
  Plot  reordered({{"Current", "A", 16, true, "current"}, {"Voltage", "V", 16, true, "voltage"}});
  Scope restored(reordered);
  REQUIRE(restored.LoadLayout(saved));
  CHECK(restored.Trigger().source == 0);
  CHECK(restored.Trigger().mode == Mode::Normal);
  CHECK(restored.Trigger().edge == Edge::Falling);
  CHECK(restored.Trigger().decimation == 3);
  CHECK(restored.GetChannel(0).panel == 1);
  CHECK(restored.GetChannel(0).axis == 1);
  CHECK(restored.GetChannel(0).color.z == 0.3f);
  CHECK(restored.GetVertical(1, 1).max == 7);
  CHECK_FALSE(restored.Linked());
  REQUIRE(scope.LoadLayout(file.string()));
  REQUIRE(scope.SaveLayout(saved));
  CHECK(read(saved) == original);
  for (const char* bad : {"{", "{\"version\":2}", "{\"version\":1,\"columns\":[]}"}) {
    std::ofstream(file) << bad;
    CHECK_FALSE(scope.LoadLayout(file.string()));
    CHECK_FALSE(scope.LayoutError().empty());
    REQUIRE(scope.SaveLayout(saved));
    CHECK(read(saved) == original);
  }
  CHECK(scope.RemovePlot(extra));
  CHECK(scope.RemoveColumn(column));
  CHECK(scope.GetChannel(1).panel == 1);
  CHECK(scope.RemovePlot(1));
  CHECK(scope.GetChannel(1).panel == 0);
  CHECK_FALSE(scope.RemovePlot(0));
  CHECK_FALSE(scope.RemoveColumn(0));
  std::filesystem::remove(file);
  std::filesystem::remove(saved);
}

TEST_CASE("Compact numbers preserve the source value") {
  CHECK(std::string(FormatCount(1234567).text) == "1.235M");
  CHECK(std::string(FormatCount(123456).text) == "123.5k");
  CHECK(std::string(FormatCount(1234).text) == "1234");
  CHECK(std::string(FormatNumber(0.000001234567).text) == "1.2346u");
  CHECK(std::string(FormatNumber(1.5, "s").text) == "1.5 s");
  CHECK(ParseNumber("1.5", "s", 1e6) == 1500000);
  CHECK(ParseNumber("1.5 s", "s", 1000) == 1500);
  CHECK(ParseNumber("1.5ms", "s", 1e6) == 1500);
  CHECK(ParseNumber("1.5k") == 1500);
  CHECK(ParseNumber("1.5e-3", "s", 1e6) == 1500);
  CHECK_FALSE(ParseNumber("1.5kg", "s", 1e6));
  Context context;
  Plot plot({{"voltage", "V", 32}});
  Settings settings;
  settings.level = 3.1415926535;
  Scope scope(plot, 1, settings);
  context.Draw(scope, nullptr, "Trigger");
  context.Draw(scope);
  CHECK(scope.Trigger().level == settings.level);
}

TEST_CASE("Timing controls display natural units without changing the window") {
  Context context;
  Plot plot({{"voltage", "V", 32}});
  Settings settings;
  settings.mode = Mode::Normal;
  settings.preUs = 1000000;
  settings.postUs = 250000;
  settings.holdoffUs = 50;
  Scope scope(plot, 1, settings);
  std::string log;
  context.Draw(scope, nullptr, "Trigger", &log);
  CHECK(log.find("1 s") != std::string::npos);
  CHECK(log.find("250 ms") != std::string::npos);
  CHECK(log.find("50 us") != std::string::npos);
  CHECK(scope.Trigger().preUs == 1000000);
  scope.SetSpan(0, 1000001);
  const auto before = scope.VisibleRange(0);
  context.Draw(scope, nullptr, nullptr, &log);
  CHECK(log.find("1 s") != std::string::npos);
  CHECK(scope.VisibleRange(0).max - scope.VisibleRange(0).min == before.max - before.min);
}

TEST_CASE("Each incomplete capture shows one notice across its signals") {
  Context context;
  Plot first({{"a", "V", 8}, {"b", "V", 8}});
  Plot second({{"c", "V", 8}, {"d", "V", 8}});
  Settings settings;
  settings.mode = Mode::Auto;
  settings.postUs = 10;
  Scope left(first, 1, settings);
  Scope right(second, 1, settings);
  for (auto* plot : {&first, &second}) {
    plot->Push(0, {1, -1});
    plot->Push(0, {2, 1});
    REQUIRE(plot->AdvanceTime(2000000));
    REQUIRE(plot->Publish());
  }
  std::string log;
  context.Draw(left, &right, nullptr, &log);
  const auto one = log.find("Trigger incomplete");
  REQUIRE(one != std::string::npos);
  const auto two = log.find("Trigger incomplete", one + 1);
  REQUIRE(two != std::string::npos);
  CHECK(log.find("Trigger incomplete", two + 1) == std::string::npos);
}

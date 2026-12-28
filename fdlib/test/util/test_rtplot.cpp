#include "util/rtplot/RtPlot.h"
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <cmath>
#include <thread>
using namespace RtPlot;
TEST_CASE("Wrapped history and isolated backwards rejection") {
  Plot   plot({{"a", "V", 3}, {"b", "A", 1}});
  Sample batch[] = {{1, 0}, {2, 1}, {3, 2}, {4, 3}, {5, 4}};
  REQUIRE(plot.Push(0, batch, 5));
  std::vector<Sample> samples;
  plot.Read(0, 0, 4, samples);
  REQUIRE(samples.size() == 2);
  CHECK(samples.front().timeUs == 3);
  CHECK(samples.back().timeUs == 4);
  plot.Push(1, {10, 0});
  CHECK_FALSE(plot.Push(0, {1, 0}));
  plot.Read(1, 0, 10, samples);
  REQUIRE(samples.size() == 1);
  CHECK(samples.front().timeUs == 10);
  plot.Read(0, 0, 10, samples);
  REQUIRE(samples.size() == 3);
  CHECK(samples.front().timeUs == 3);
}
TEST_CASE("Hysteresis, independent rates and post-trigger readiness") {
  Plot     plot({{"slow", "V", 8}, {"fast", "A", 16}});
  Settings settings;
  settings.mode       = Mode::Normal;
  settings.source     = 1;
  settings.preUs      = 4;
  settings.postUs     = 3;
  settings.hysteresis = 1;
  settings.edge       = GENERATE(Edge::Rising, Edge::Falling);
  const int sign      = settings.edge == Edge::Rising ? 1 : -1;
  plot.Configure(settings);
  Frame frame;
  plot.Push(1, {1, -0.1 * sign});
  plot.Push(1, {2, 0.1 * sign});
  CHECK_FALSE(plot.Update(frame));
  plot.Push(1, {3, -1.0 * sign});
  plot.Push(1, {4, -0.1 * sign});
  plot.Push(1, {5, 0});
  plot.Push(0, {2, 4});
  plot.Push(0, {7, 5});
  CHECK_FALSE(plot.Update(frame));
  plot.Push(1, {9, 1});
  CHECK_FALSE(plot.Update(frame));
  plot.Push(0, {10, 6});
  REQUIRE(plot.Update(frame));
  CHECK(frame.triggerUs == 5);
  CHECK(frame.beginUs == 1);
  CHECK(frame.endUs == 8);
  CHECK(frame.traces[0].size() == 2);
  CHECK(frame.traces[1].size() == 5);
  CHECK_FALSE(plot.Update(frame));
}
TEST_CASE("Auto timeout and single hold") {
  Plot     plot({{"dc", "V", 4}});
  Settings settings;
  settings.mode = Mode::Auto;
  plot.Configure(settings);
  plot.Push(0, {1, 0});
  Frame frame;
  CHECK_FALSE(plot.Update(frame));
  REQUIRE(plot.AdvanceTime(500001));
  REQUIRE(plot.Update(frame));
  CHECK_FALSE(frame.triggerUs);
  settings.mode = Mode::Single;
  plot.Configure(settings);
  plot.Push(0, {2, -1});
  plot.Push(0, {3, 1});
  REQUIRE(plot.Update(frame));
  plot.Push(0, {4, -1});
  plot.Push(0, {5, 1});
  CHECK_FALSE(plot.Update(frame));
  CHECK(frame.triggerUs == 3);
  plot.Read(0, 5, 5, frame.traces[0]);
  CHECK(frame.traces[0].size() == 1);
}
TEST_CASE("Concurrent rolling snapshots") {
  Plot        plot({{"a", "V", 64}});
  std::thread producer([&] {
    for (int i = 0; i < 20000; ++i) plot.Push(0, {i, double(i)});
  });
  Frame       frame;
  bool        valid = true;
  do {
    if (!plot.Update(frame)) continue;
    const auto& trace  = frame.traces.front();
    valid             &= trace.size() <= 64;
    for (std::size_t i = 1; i < trace.size(); ++i) valid &= trace[i].timeUs == trace[i - 1].timeUs + 1;
  } while (frame.endUs < 19999);
  producer.join();
  CHECK(valid);
}
TEST_CASE("Holdoff and rearming") {
  Plot     plot({{"a", "V", 8}});
  Settings settings;
  settings.mode      = Mode::Normal;
  settings.holdoffUs = 5;
  plot.Configure(settings);
  Frame frame;
  plot.Push(0, {1, -1});
  plot.Push(0, {2, 1});
  REQUIRE(plot.Update(frame));
  plot.Push(0, {3, -1});
  plot.Push(0, {4, 1});
  CHECK_FALSE(plot.Update(frame));
  plot.Push(0, {6, -1});
  plot.Push(0, {7, 1});
  REQUIRE(plot.Update(frame));
  CHECK(frame.triggerUs == 7);
}
TEST_CASE("Auto uses a separate completion deadline") {
  Plot     plot({{"a", "V", 8}});
  Settings settings;
  settings.mode              = Mode::Auto;
  settings.postUs            = 10;
  settings.completionTimeout = std::chrono::milliseconds(900);
  plot.Configure(settings);
  plot.Push(0, {1, -1});
  plot.Push(0, {2, 1});
  Frame frame;
  CHECK_FALSE(plot.Update(frame));
  REQUIRE(plot.AdvanceTime(500002));
  CHECK_FALSE(plot.Update(frame));
  REQUIRE(plot.AdvanceTime(900002));
  REQUIRE(plot.Update(frame));
  CHECK(frame.triggerUs == 2);
  CHECK(frame.timedOut);
  CHECK(frame.incomplete == std::vector<std::size_t>{0});
  CHECK(frame.endUs == 12);
  plot.Push(0, {12, 1});
  CHECK_FALSE(plot.Update(frame));
}
TEST_CASE("Completion freezes the available window through wrap and late delivery") {
  Plot     plot({{"fast", "V", 4}, {"late", "A", 8}, {"disabled", "", 1, false}});
  Settings settings;
  settings.mode   = Mode::Normal;
  settings.preUs  = 2;
  settings.postUs = 1;
  plot.Configure(settings);
  REQUIRE_FALSE(plot.Push(2, {1, 1}));
  plot.Push(0, {1, -1});
  plot.Push(0, {2, -1});
  plot.Push(0, {3, 1});
  for (int i = 4; i < 20; ++i) plot.Push(0, {i, 1});
  plot.Push(1, {0, 1});
  plot.Push(1, {2, 2});
  Frame frame;
  CHECK_FALSE(plot.Update(frame));
  REQUIRE(plot.AdvanceTime(500003));
  plot.Push(1, {4, 4});
  REQUIRE(plot.Update(frame));
  CHECK(frame.timedOut);
  CHECK(frame.incomplete == std::vector<std::size_t>{1});
  REQUIRE(frame.traces[0].size() == 4);
  CHECK(frame.traces[0].front().timeUs == 1);
  CHECK(frame.traces[0].back().timeUs == 4);
  REQUIRE(frame.traces[1].size() == 1);
  CHECK(frame.traces[1].front().timeUs == 2);
  CHECK(frame.traces[2].empty());
}
TEST_CASE("Shared rows preserve equal timestamps and explicit gaps") {
  Plot     plot({{"a", "V", 4}, {"b", "A", 4}}, Delivery::Shared);
  Settings settings;
  settings.mode   = Mode::Normal;
  settings.source = 1;
  plot.Configure(settings);
  double row[] = {1, -1};
  REQUIRE(plot.PushRow(10, row, 2));
  row[1] = 1;
  REQUIRE(plot.PushRow(10, row, 2, true));
  Frame frame;
  CHECK_FALSE(plot.Update(frame));
  CHECK_FALSE(plot.PushRow(9, row, 2));
  row[1] = -1;
  REQUIRE(plot.PushRow(1000, row, 2));
  row[1] = 1;
  REQUIRE(plot.PushRow(1000, row, 2));
  REQUIRE(plot.Update(frame));
  CHECK(frame.triggerUs == 1000);
  REQUIRE(frame.traces[0].size() == 4);
  CHECK(frame.traces[0][1].gapBefore);
  CHECK(frame.traces[1][2].value == -1);
  CHECK(frame.traces[1][3].value == 1);
}
TEST_CASE("Reset cancels active capture and unpublished frames") {
  Plot plot({{"a", "V", 8}});
  plot.Push(0, {1, 1});
  REQUIRE(plot.Publish());
  plot.Reset();
  Frame frame;
  CHECK_FALSE(plot.TryTake(frame));
  Settings settings;
  settings.mode   = Mode::Single;
  settings.postUs = 2;
  plot.Configure(settings);
  plot.Push(0, {1, -1});
  plot.Push(0, {2, 1});
  plot.Reset();
  plot.Push(0, {4, 1});
  CHECK_FALSE(plot.Update(frame));
  plot.Push(0, {5, -1});
  plot.Push(0, {6, 1});
  plot.Push(0, {8, 1});
  REQUIRE(plot.Update(frame));
  CHECK(frame.triggerUs == 6);
}
TEST_CASE("Slow consumers keep their frame while publications coalesce") {
  Plot  plot({{"a", "V", 8}});
  Frame frame;
  plot.Push(0, {1, 1});
  REQUIRE(plot.Publish());
  REQUIRE(plot.TryTake(frame));
  for (int i = 2; i <= 100; ++i) {
    plot.Push(0, {i, double(i)});
    REQUIRE(plot.Publish());
  }
  CHECK(frame.endUs == 1);
  CHECK(frame.traces[0].front().value == 1);
  CHECK_FALSE(plot.Publish());
  REQUIRE(plot.TryTake(frame));
  CHECK(frame.endUs == 100);
  CHECK_FALSE(plot.TryTake(frame));
}
TEST_CASE("Independent groups publish without waiting for stalled peers") {
  Plot     stalled({{"source", "V", 8}, {"missing", "A", 8}});
  Plot     running({{"other", "V", 8}});
  Settings settings;
  settings.mode = Mode::Normal;
  stalled.Configure(settings);
  running.Configure(settings);
  stalled.Push(0, {1, -1});
  stalled.Push(0, {2, 1});
  running.Push(0, {100, -1});
  running.Push(0, {200, 1});
  CHECK_FALSE(stalled.Publish());
  REQUIRE(running.Publish());
  Frame frame;
  REQUIRE(running.TryTake(frame));
  CHECK(frame.triggerUs == 200);
  CHECK_FALSE(stalled.TryTake(frame));
  CHECK(frame.triggerUs == 200);
}
TEST_CASE("Batch rejection preserves history and trigger state") {
  Plot     plot({{"a", "V", 4}});
  Settings settings;
  settings.mode = Mode::Normal;
  plot.Configure(settings);
  plot.Push(0, {10, -1});
  Sample batch[] = {{12, 1}, {11, 1}};
  CHECK_FALSE(plot.Push(0, batch, 2));
  Frame frame;
  CHECK_FALSE(plot.Update(frame));
  REQUIRE(plot.Push(0, {10, 1}));
  REQUIRE(plot.Update(frame));
  CHECK(frame.triggerUs == 10);
  CHECK(frame.traces[0].size() == 2);
}
TEST_CASE("Capture capacity preserves earliest rows and reports truncation") {
  Plot     plot({{"a", "V", 3}});
  Settings settings;
  settings.mode   = Mode::Normal;
  settings.postUs = 3;
  plot.Configure(settings);
  Sample batch[] = {{1, -1}, {2, 1}, {3, 1}, {4, 1}, {5, 1}, {6, 1}};
  REQUIRE(plot.Push(0, batch, 6));
  Frame frame;
  REQUIRE(plot.Update(frame));
  CHECK_FALSE(frame.timedOut);
  CHECK(frame.incomplete == std::vector<std::size_t>{0});
  REQUIRE(frame.traces[0].size() == 3);
  CHECK(frame.traces[0].front().timeUs == 1);
  CHECK(frame.traces[0].back().timeUs == 3);
}
TEST_CASE("Concurrent publication retains coherent shared rows at a slower display cadence") {
  Plot              plot({{"a", "V", 4096}, {"b", "A", 4096}}, Delivery::Shared);
  constexpr int     rows = 50000;
  std::atomic<bool> done{false};
  std::thread       producer([&] {
    for (int i = 0; i < rows; ++i) {
      const double values[] = {double(i), -double(i)};
      plot.PushRow(i * 20, values, 2);
    }
    done = true;
  });
  Frame             frame;
  bool              valid = true;
  do {
    plot.Publish();
    if (plot.TryTake(frame)) {
      const auto& a  = frame.traces[0];
      const auto& b  = frame.traces[1];
      valid         &= a.size() <= 4096 && b.size() <= 4096;
      for (const auto& sample : a) valid &= sample.value == sample.timeUs / 20;
      for (const auto& sample : b) valid &= sample.value == -sample.timeUs / 20;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1));
  } while (!done);
  producer.join();
  plot.Publish();
  plot.TryTake(frame);
  CHECK(valid);
  CHECK(frame.endUs == (rows - 1) * 20);
  CHECK(frame.traces[0].size() == 4096);
  CHECK(frame.traces[1].size() == 4096);
}
TEST_CASE("Pixel reduction preserves short extrema in time order and separates gaps") {
  std::vector<Sample> samples;
  for (int i = 0; i < 1000; ++i) samples.push_back({i, 0});
  samples[37].value     = 12;
  samples[38].value     = -7;
  samples[52].gapBefore = true;
  std::vector<Point> points;
  Reduce(samples, {0, 999}, 10, points);
  REQUIRE(points.size() < 50);
  CHECK(points[0].timeUs == 0);
  CHECK(points[1].value == 12);
  CHECK(points[2].value == -7);
  CHECK(points[3].timeUs == 51);
  CHECK(std::isnan(points[4].value));
  CHECK(points[5].timeUs == 52);
  CHECK(points.back().timeUs == 999);
  CHECK(samples[37].value == 12);
  Reduce(samples, {36.5, 38.5}, 100, points);
  REQUIRE(points.size() == 4);
  CHECK(points.front().timeUs == 36);
  CHECK(points.back().timeUs == 39);
  Reduce(samples, {0, 100}, 0, points);
  CHECK(points.empty());
}
TEST_CASE("Queued trigger edits coalesce and apply on the visualization worker") {
  Plot     plot({{"a", "V", 32}});
  Settings config;
  config.mode = Mode::Single;
  plot.RequestConfigure(config);
  config.level = 10;
  plot.RequestConfigure(config);
  CHECK_FALSE(plot.Publish());
  plot.Push(0, {1, -1});
  plot.Push(0, {2, 1});
  CHECK_FALSE(plot.Publish());
  plot.Push(0, {3, 11});
  REQUIRE(plot.Publish());
  Frame frame;
  REQUIRE(plot.TryTake(frame));
  CHECK(frame.triggerUs == 3);
}
TEST_CASE("Acquisition decimation preserves raw trigger and completion timestamps") {
  Plot     plot({{"source", "V", 8}, {"slow", "A", 8}});
  Settings settings;
  settings.mode       = Mode::Normal;
  settings.decimation = 4;
  settings.postUs     = 4;
  plot.Configure(settings);
  Sample batch[] = {{0, -1}, {1, -1}, {2, 1}, {3, -1}, {4, -1}, {5, -1}, {6, -1}};
  REQUIRE(plot.Push(0, batch, std::size(batch)));
  REQUIRE(plot.Push(1, {0, 2}));
  REQUIRE(plot.Push(1, {5, 3}));
  CHECK_FALSE(plot.Push(1, {4, 4}));
  Frame frame;
  CHECK_FALSE(plot.Update(frame));
  REQUIRE(plot.Push(1, {6, 5}));
  REQUIRE(plot.Update(frame));
  CHECK(frame.triggerUs == 2);
  CHECK(frame.endUs == 6);
  CHECK(frame.incomplete.empty());
  REQUIRE(frame.traces[0].size() == 2);
  CHECK(frame.traces[0][1].timeUs == 4);
  CHECK(frame.traces[1].size() == 1);
}
TEST_CASE("Acquisition decimation restarts on gaps, reset and factor changes") {
  Plot     plot({{"a", "V", 4}});
  Settings settings;
  settings.decimation = 3;
  plot.Configure(settings);
  Sample batch[] = {{0, 0}, {1, 1}, {2, 2}, {3, 3}, {4, 4, true}, {5, 5}};
  REQUIRE(plot.Push(0, batch, std::size(batch)));
  REQUIRE(plot.Push(0, {6, 6}));
  REQUIRE(plot.Push(0, {7, 7}));
  std::vector<Sample> history;
  plot.Read(0, 0, 10, history);
  REQUIRE(history.size() == 4);
  CHECK(history[1].timeUs == 3);
  CHECK(history[2].gapBefore);
  CHECK(history.back().timeUs == 7);
  settings.decimation = 0;
  REQUIRE_THROWS_AS(plot.Configure(settings), std::invalid_argument);
  settings.decimation = 2;
  plot.RequestConfigure(settings);
  Frame frame;
  REQUIRE(plot.Update(frame));
  CHECK(frame.traces[0].empty());
  CHECK_FALSE(plot.Push(0, {6, 6}));
  REQUIRE(plot.Push(0, {8, 8}));
  REQUIRE(plot.Push(0, {9, 9}));
  REQUIRE(plot.Push(0, {10, 10}));
  REQUIRE(plot.Update(frame));
  CHECK(frame.traces[0].size() == 2);
  plot.Reset();
  REQUIRE(plot.Push(0, {1, 1}));
  REQUIRE(plot.Update(frame));
  REQUIRE(frame.traces[0].size() == 1);
  CHECK(frame.traces[0].front().timeUs == 1);
}
TEST_CASE("Acquisition decimation fits a one-second 20 kHz capture into 4096 shared rows") {
  Plot     plot({{"a", "V", 4096}, {"b", "A", 4096}}, Delivery::Shared);
  Settings settings;
  settings.mode              = Mode::Normal;
  settings.preUs             = 200000;
  settings.postUs            = 800000;
  settings.decimation        = 5;
  settings.completionTimeout = std::chrono::milliseconds(1500);
  plot.Configure(settings);
  bool accepted = true;
  for (int i = 0; i <= 20000; ++i) {
    const double row[]  = {i < 4000 ? -1.0 : 1.0, double(i)};
    accepted           &= plot.PushRow(i * 50, row, 2);
  }
  REQUIRE(accepted);
  Frame frame;
  REQUIRE(plot.Update(frame));
  CHECK_FALSE(frame.timedOut);
  CHECK(frame.incomplete.empty());
  CHECK(frame.triggerUs == 200000);
  CHECK(frame.beginUs == 0);
  CHECK(frame.endUs == 1000000);
  REQUIRE(frame.traces[0].size() == 4001);
  REQUIRE(frame.traces[1].size() == 4001);
  CHECK(frame.traces[1][1].timeUs == 250);
  CHECK(frame.traces[1].back().value == 20000);
}
TEST_CASE("External time controls Auto independently of polling and group origin") {
  Plot     paused({{"a", "V", 8}});
  Plot     running({{"b", "A", 8}});
  Settings settings;
  settings.mode    = Mode::Auto;
  settings.timeout = std::chrono::milliseconds(10);
  paused.Configure(settings);
  running.Configure(settings);
  constexpr Time origin = 9000000000;
  REQUIRE(paused.Push(0, {origin, 1}));
  REQUIRE(running.Push(0, {3, 1}));
  Frame frame;
  for (int i = 0; i < 100; ++i) {
    CHECK_FALSE(paused.Publish());
    CHECK_FALSE(paused.Update(frame));
  }
  REQUIRE(running.AdvanceTime(10003));
  REQUIRE(running.Update(frame));
  CHECK(frame.endUs == 3);
  CHECK_FALSE(paused.Update(frame));
  REQUIRE(paused.AdvanceTime(origin + 9999));
  CHECK_FALSE(paused.AdvanceTime(origin + 9998));
  CHECK_FALSE(paused.Update(frame));
  REQUIRE(paused.AdvanceTime(origin + 10000));
  REQUIRE(paused.Update(frame));
  CHECK(frame.endUs == origin);
  CHECK_FALSE(paused.Update(frame));
  REQUIRE(paused.Push(0, {origin + 10001, 2}));
  REQUIRE(paused.Update(frame));
  CHECK(frame.endUs == origin + 10001);
  paused.Reset();
  CHECK_FALSE(paused.AdvanceTime(-1));
  REQUIRE(paused.AdvanceTime(0));
  REQUIRE(paused.Push(0, {1, 1}));
  CHECK_FALSE(paused.Update(frame));
  REQUIRE(paused.AdvanceTime(10000));
  REQUIRE(paused.Update(frame));
  CHECK(frame.endUs == 1);
}
TEST_CASE("External time jumps freeze partial captures before late samples") {
  Plot     plot({{"a", "V", 16}, {"b", "A", 16}});
  Settings settings;
  settings.mode              = Mode::Normal;
  settings.postUs            = 5000;
  settings.completionTimeout = std::chrono::milliseconds(10);
  plot.Configure(settings);
  plot.Push(0, {1000, -1});
  plot.Push(0, {2000, 1});
  plot.Push(0, {7000, 1});
  for (int i = 0; i < 100; ++i) CHECK_FALSE(plot.Publish());
  REQUIRE(plot.AdvanceTime(11999));
  CHECK_FALSE(plot.Publish());
  REQUIRE(plot.AdvanceTime(50000));
  REQUIRE(plot.Push(1, {7000, 9}));
  REQUIRE(plot.Publish());
  Frame frame;
  REQUIRE(plot.TryTake(frame));
  CHECK(frame.timedOut);
  CHECK(frame.incomplete == std::vector<std::size_t>{1});
  CHECK(frame.traces[1].empty());
  CHECK(frame.triggerUs == 2000);
  CHECK(frame.endUs == 7000);
}
TEST_CASE("External time and holdoff are independent of publication cadence") {
  Plot     fast({{"a", "V", 4}});
  Plot     slow({{"a", "V", 4}});
  Settings settings;
  settings.mode      = Mode::Normal;
  settings.holdoffUs = 5;
  settings.preUs     = 1;
  settings.postUs    = 1;
  fast.Configure(settings);
  slow.Configure(settings);
  Sample batch[] = {{1, -1}, {2, 1}, {3, -1}, {4, 1}, {5, -1}, {7, 1}, {8, -1}, {9, 1}, {10, -1}, {11, 1}};
  REQUIRE(slow.Push(0, batch, std::size(batch)));
  Frame frame;
  for (const auto& sample : batch) {
    REQUIRE(fast.Push(0, sample));
    fast.Update(frame);
  }
  REQUIRE(frame.triggerUs == 7);
  Frame delayed;
  REQUIRE(slow.Update(delayed));
  CHECK(delayed.triggerUs == frame.triggerUs);
  CHECK(delayed.beginUs == 6);
  CHECK(delayed.endUs == 8);
  REQUIRE(delayed.traces[0].size() == 2);
  CHECK(delayed.traces[0][0].timeUs == 7);
  CHECK(delayed.traces[0][1].timeUs == 8);
  CHECK_FALSE(slow.Update(delayed));
}
TEST_CASE("Independent rings retain their own samples through wrap without a GUI") {
  Plot plot({{"a", "V", 4}, {"b", "A", 4}});
  REQUIRE(plot.Push(1, {100, 2}));
  for (int i = 0; i < 10; ++i) REQUIRE(plot.Push(0, {100 + i * 5000, double(i)}));
  Frame frame;
  REQUIRE(plot.Update(frame));
  CHECK(frame.originUs == 100);
  CHECK(frame.beginUs == 100);
  CHECK(frame.endUs == 45100);
  REQUIRE(frame.traces[0].size() == 4);
  for (int i = 0; i < 4; ++i) CHECK(frame.traces[0][i].timeUs == 30100 + i * 5000);
  REQUIRE(frame.traces[1].size() == 1);
  CHECK(frame.traces[1].front().timeUs == 100);
}

TEST_CASE("Rolling history and source time survive decimation and wrap independently of viewport") {
  Plot     plot({{"a", "V", 4}});
  Settings settings;
  settings.decimation = 2;
  settings.preUs      = 1;
  plot.Configure(settings);
  for (int i = 0; i < 10; ++i) REQUIRE(plot.Push(0, {1000 + i * 10, double(i)}));
  Frame frame;
  REQUIRE(plot.Update(frame));
  CHECK(frame.originUs == 1000);
  CHECK(frame.beginUs == 1020);
  CHECK(frame.endUs == 1090);
  REQUIRE(frame.traces[0].size() == 4);
  CHECK(frame.traces[0].back().timeUs == 1080);
  plot.Reset();
  REQUIRE(plot.Push(0, {10, 0}));
  REQUIRE(plot.Update(frame));
  CHECK(frame.originUs == 10);
}

TEST_CASE("Trigger snapshots preserve the active capture and its eventual publication") {
  Plot plot({{"a", "V", 16}});
  Settings settings;
  settings.mode = Mode::Single;
  settings.level = 1;
  settings.preUs = 2;
  settings.postUs = 4;
  plot.Configure(settings);
  Frame frame;
  CHECK_FALSE(plot.SnapshotTrigger(frame));
  REQUIRE(plot.Push(0, {1, 0}));
  REQUIRE(plot.Push(0, {2, 2}));
  REQUIRE(plot.Push(0, {3, 3}));
  REQUIRE(plot.SnapshotTrigger(frame));
  CHECK(frame.triggerUs == 2);
  REQUIRE(frame.traces[0].size() == 3);
  CHECK(frame.traces[0].back().timeUs == 3);
  CHECK(frame.incomplete.size() == 1);
  CHECK_FALSE(plot.Publish());
  REQUIRE(plot.Push(0, {6, 4}));
  REQUIRE(plot.SnapshotTrigger(frame));
  CHECK(frame.incomplete.empty());
  REQUIRE(plot.Publish());
  REQUIRE(plot.TryTake(frame));
  CHECK(frame.traces[0].size() == 4);
  CHECK(frame.traces[0].back().timeUs == 6);
}

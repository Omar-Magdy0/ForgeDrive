#include "HdfUtil.h"
#include <H5Cpp.h>
#include <atomic>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
#include <thread>
using namespace HdfUtil;
namespace {
struct Recording {
  std::string path = (std::filesystem::temp_directory_path() / ("hdf-" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + ".h5"))
                         .string();
  ~Recording() { std::filesystem::remove(path); }
};
} // namespace
TEST_CASE("HDF5 independent clocks, typed channels and final drain") {
  Recording recording;
  Recorder  recorder;
  Options   options;
  options.chunkRows       = 2;
  options.deflate         = 4;
  options.metadata["run"] = "test";
  REQUIRE(recorder.Open(recording.path,
                        {{"fast", {{"current", "A", static_cast<const int16_t*>(nullptr), 0.5, 1}, {"voltage", "V", static_cast<const float*>(nullptr)}}},
                         {"slow", {{"ticks", "", static_cast<const uint64_t*>(nullptr)}}}},
                        options));
  int64_t  time[]    = {1, 2, 7};
  int16_t  current[] = {-3, 4, 6};
  float    voltage[] = {1.25f, 2, 3};
  uint64_t ticks     = UINT64_MAX;
  Column   fast[]    = {current, voltage};
  Column   slow      = &ticks;
  CHECK(recorder.Append(0, time, 1, &slow, 1) == Result::Invalid);
  REQUIRE(recorder.Append(0, time, 2, fast, 2) == Result::Accepted);
  REQUIRE(recorder.Flush());
  REQUIRE(recorder.Append(1, time + 2, 1, &slow, 1) == Result::Accepted);
  Column last[] = {current + 2, voltage + 2};
  REQUIRE(recorder.Append(0, time + 2, 1, last, 2) == Result::Accepted);
  REQUIRE(recorder.Close());
  CHECK(recorder.Append(0, time, 1, fast, 2) == Result::Closed);
  H5::H5File  file(recording.path, H5F_ACC_RDONLY);
  std::string run;
  auto        attr = file.openGroup("metadata").openAttribute("run");
  attr.read(attr.getStrType(), run);
  CHECK(run == "test");
  auto data = file.openDataSet("groups/fast/signals/current");
  CHECK(data.getDataType() == H5::PredType::STD_I16LE);
  double scale;
  data.openAttribute("scale").read(H5::PredType::NATIVE_DOUBLE, &scale);
  CHECK(scale == 0.5);
  auto    properties = data.getCreatePlist();
  hsize_t chunk;
  properties.getChunk(1, &chunk);
  CHECK(chunk == 2);
  REQUIRE(properties.getNfilters() == 2);
  CHECK(H5Pget_filter2(properties.getId(), 0, nullptr, nullptr, nullptr, 0, nullptr, nullptr) == H5Z_FILTER_SHUFFLE);
  CHECK(H5Pget_filter2(properties.getId(), 1, nullptr, nullptr, nullptr, 0, nullptr, nullptr) == H5Z_FILTER_DEFLATE);
  int16_t values[3];
  float   volts[3];
  int64_t times[3];
  REQUIRE(data.getSpace().getSimpleExtentNpoints() == 3);
  data.read(values, H5::PredType::NATIVE_INT16);
  file.openDataSet("groups/fast/time_ns").read(times, H5::PredType::NATIVE_INT64);
  file.openDataSet("groups/fast/signals/voltage").read(volts, H5::PredType::NATIVE_FLOAT);
  for (int i = 0; i < 3; ++i) {
    CHECK(values[i] == current[i]);
    CHECK(times[i] == time[i]);
    CHECK(volts[i] == voltage[i]);
  }
  uint64_t result;
  file.openDataSet("groups/slow/signals/ticks").read(&result, H5::PredType::NATIVE_UINT64);
  CHECK(result == ticks);
}
TEST_CASE("HDF5 exclusive creation and bounded queue loss") {
  Recording recording;
  Recorder  recorder;
  Options   options;
  options.queueBatches      = 1;
  options.batchRows         = 4;
  std::vector<Group> groups = {{"g", {{"x", "", static_cast<const int64_t*>(nullptr)}}}};
  REQUIRE(recorder.Open(recording.path, groups, options));
  int64_t sample   = 1;
  Column  column   = &sample;
  size_t  accepted = 0;
  for (int i = 0; i < 1000; ++i) {
    auto result = recorder.Append(0, &sample, 1, &column, 1);
    REQUIRE((result == Result::Accepted || result == Result::Full));
    accepted += result == Result::Accepted;
  }
  CHECK(recorder.Dropped(0) == 1000 - accepted);
  CHECK(recorder.Stats().droppedRows > 0);
  REQUIRE(recorder.Close());
  CHECK_FALSE(recorder.Open(recording.path, groups));
  CHECK_FALSE(recorder.Error().empty());
  H5::H5File file(recording.path, H5F_ACC_RDONLY);
  auto       data = file.openDataSet("groups/g/time_ns");
  CHECK(data.getCreatePlist().getNfilters() == 0);
  CHECK(data.getSpace().getSimpleExtentNpoints() == accepted);
  uint64_t dropped;
  file.openGroup("groups/g").openAttribute("dropped_rows").read(H5::PredType::NATIVE_UINT64, &dropped);
  CHECK(dropped == 1000 - accepted);
}
TEST_CASE("HDF5 overwrite requires explicit opt-in") {
  Recording          recording;
  Recorder           recorder;
  std::vector<Group> groups = {{"g", {{"x", "V", static_cast<const float*>(nullptr)}}}};
  REQUIRE(recorder.Open(recording.path, groups));
  int64_t time   = 12;
  float   x      = 2;
  Column  column = &x;
  REQUIRE(recorder.Append(0, &time, 1, &column, 1) == Result::Accepted);
  REQUIRE(recorder.Close());
  Options options;
  options.overwrite = true;
  REQUIRE(recorder.Open(recording.path, groups, options));
  REQUIRE(recorder.Close());
  H5::H5File file(recording.path, H5F_ACC_RDONLY);
  CHECK(file.openDataSet("groups/g/time_ns").getSpace().getSimpleExtentNpoints() == 0);
}
TEST_CASE("HDF5 row budget, mixed-rate wrap and concurrent statistics") {
  Recording recording;
  Recorder  recorder;
  Options   options;
  options.batchRows         = 4;
  options.chunkRows         = 4;
  std::vector<Group> groups = {{"fast", {{"v", "V", static_cast<const double*>(nullptr)}}}, {"slow", {{"i", "A", static_cast<const int16_t*>(nullptr)}}}};
  options.queueBytes        = 4 * (8 + 8 + 8 + 2);
  CHECK_FALSE(recorder.Open(recording.path, groups, options));
  options.queueBytes = 7 * (8 + 8 + 8 + 2);
  REQUIRE(recorder.Open(recording.path, groups, options));
  CHECK(recorder.Stats().capacityRowsPerGroup == 6);
  CHECK(recorder.Stats().bufferBytes == options.queueBytes);
  std::atomic<bool> running{true};
  std::atomic<bool> valid{true};
  std::thread       monitor([&] {
    while (running) {
      const auto stats = recorder.Stats();
      if (stats.queuedRows > 12 || stats.peakRows > 12) valid = false;
      std::this_thread::yield();
    }
  });
  for (int i = 0; i < 30; ++i) {
    int64_t time[]   = {i * 100, i * 100 + 1, i * 100 + 8, i * 100 + 99};
    double  values[] = {double(i), double(i + 1), double(i + 2), double(i + 3)};
    Column  fast     = values;
    CHECK(recorder.Append(0, time, 4, &fast, 1) == Result::Accepted);
    if (i % 3 == 0) {
      int16_t sample = i;
      Column  slow   = &sample;
      CHECK(recorder.Append(1, time, 1, &slow, 1) == Result::Accepted);
    }
    CHECK(recorder.Flush());
  }
  running = false;
  monitor.join();
  CHECK(valid);
  REQUIRE(recorder.Close());
  auto stats = recorder.Stats();
  CHECK(stats.acceptedRows == 130);
  CHECK(stats.persistedRows == 130);
  CHECK(stats.queuedRows == 0);
  CHECK(stats.peakRows >= 4);
  CHECK(stats.droppedRows == 0);
  H5::H5File file(recording.path, H5F_ACC_RDONLY);
  auto       data = file.openDataSet("groups/fast/signals/v");
  REQUIRE(data.getSpace().getSimpleExtentNpoints() == 120);
  double values[120];
  data.read(values, H5::PredType::NATIVE_DOUBLE);
  for (int i = 0; i < 120; ++i) CHECK(values[i] == i / 4 + i % 4);
  CHECK(file.openDataSet("groups/slow/time_ns").getSpace().getSimpleExtentNpoints() == 10);
}
TEST_CASE("HDF5 sparse rows drain without waiting for another group") {
  Recording recording;
  Recorder  recorder;
  REQUIRE(recorder.Open(recording.path, {{"g", {{"x", "V", static_cast<const double*>(nullptr)}}}}));
  int64_t time   = 5;
  double  value  = 2;
  Column  column = &value;
  REQUIRE(recorder.Append(0, &time, 1, &column, 1) == Result::Accepted);
  const auto limit = std::chrono::steady_clock::now() + std::chrono::seconds(2);
  while (!recorder.Stats().persistedRows && std::chrono::steady_clock::now() < limit) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  CHECK(recorder.Stats().persistedRows == 1);
  REQUIRE(recorder.Close());
}

TEST_CASE("HDF5 drains a sustained burst with independent writer and submission sizes") {
  Recording recording;
  Recorder recorder;
  Options options;
  options.queueBatches = 128;
  options.batchRows = 256;
  options.writerRows = 4096;
  options.latencyMs = 1000;
  REQUIRE(recorder.Open(recording.path, {{"g", {{"v", "", static_cast<const int64_t*>(nullptr)}}}}, options));
  std::vector<int64_t> samples(32761);
  for (size_t i = 0; i < samples.size(); ++i) samples[i] = i * 17;
  for (size_t i = 0; i < samples.size(); i += 256) {
    Column data = samples.data() + i;
    REQUIRE(recorder.Append(0, samples.data() + i, std::min<size_t>(256, samples.size() - i), &data, 1) == Result::Accepted);
  }
  REQUIRE(recorder.Close());
  const auto stats = recorder.Stats();
  CHECK(stats.submittedRows == samples.size());
  CHECK(stats.persistedRows == samples.size());
  CHECK(stats.pendingRows == 0);
  CHECK(stats.batches == 8);
  CHECK(stats.maxBatchRows == 4096);
  CHECK_FALSE(stats.failed);
  H5::H5File file(recording.path, H5F_ACC_RDONLY);
  std::vector<int64_t> readback(samples.size());
  for (const char* path : {"groups/g/time_ns", "groups/g/signals/v"}) {
    auto dataset = file.openDataSet(path);
    REQUIRE(dataset.getSpace().getSimpleExtentNpoints() == samples.size());
    dataset.read(readback.data(), H5::PredType::NATIVE_INT64);
    CHECK(readback == samples);
  }
}

TEST_CASE("Synchronous HDF5 writes use caller columns without a queue") {
  Recording recording;
  Recorder recorder;
  Options options;
  options.synchronous = true;
  options.queueBatches = 0;
  options.deflate = 3;
  REQUIRE(recorder.Open(recording.path, {{"g", {{"v", "", static_cast<const double*>(nullptr)}}}}, options));
  std::vector<int64_t> times(1024);
  std::vector<double> values(1024);
  Column column = values.data();
  for (size_t block = 0; block < 33; ++block) {
    for (size_t i = 0; i < times.size(); ++i) {
      times[i] = block * 1024 + i;
      values[i] = times[i] + 0.25;
    }
    REQUIRE(recorder.Append(0, times.data(), block == 32 ? 7 : 1024, &column, 1) == Result::Accepted);
  }
  const auto stats = recorder.Stats();
  CHECK(stats.bufferBytes == 0);
  CHECK(stats.capacityRows == 0);
  CHECK(stats.persistedRows == 32775);
  CHECK(stats.batches == 33);
  REQUIRE(recorder.Close());
  H5::H5File file(recording.path, H5F_ACC_RDONLY);
  auto dataset = file.openDataSet("groups/g/signals/v");
  REQUIRE(dataset.getSpace().getSimpleExtentNpoints() == 32775);
  values.resize(32775);
  dataset.read(values.data(), H5::PredType::NATIVE_DOUBLE);
  for (size_t i = 0; i < values.size(); ++i) REQUIRE(values[i] == i + 0.25);
}

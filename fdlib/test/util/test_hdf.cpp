#include "HdfUtil.h"
#include <H5Cpp.h>
#include <catch2/catch_test_macros.hpp>
#include <chrono>
#include <filesystem>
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
  CHECK(properties.getNfilters() == 1);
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

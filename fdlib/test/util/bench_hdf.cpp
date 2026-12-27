#include "HdfUtil.h"
#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <iostream>
#include <thread>
#include <vector>
using namespace HdfUtil;
using Clock = std::chrono::steady_clock;
int main(int argc, char** argv) {
  if (argc != 6) {
    std::cerr << "Usage: hdf_benchmark rate batch seconds deflate new-file.h5\n";
    return 1;
  }
  size_t rate = std::stoul(argv[1]), batch = std::stoul(argv[2]), seconds = std::stoul(argv[3]);
  if (!rate || !batch || batch > 1024 || !seconds) return 1;
  Options options;
  options.queueBatches = 32;
  options.deflate      = std::stoul(argv[4]);
  Group                            group{"shared"};
  std::vector<std::vector<double>> channels(27, std::vector<double>(batch));
  std::vector<Column>              columns;
  for (size_t i = 0; i < channels.size(); ++i) {
    group.signals.push_back({"s" + std::to_string(i), "V", static_cast<const double*>(nullptr)});
    columns.emplace_back(channels[i].data());
  }
  std::vector<int64_t> time(batch);
  std::vector<int64_t> latency;
  const size_t stride = 1 + (rate * seconds / batch) / 65536;
  latency.reserve(65536);
  Recorder   recorder;
  const auto path = std::string(argv[5]);
  if (!recorder.Open(path, {group}, options)) return 1;
  size_t accepted = 0;
  auto   begin    = Clock::now();
  for (size_t i = 0; i < rate * seconds; i += batch) {
    size_t n = std::min(batch, rate * seconds - i);
    for (size_t j = 0; j < n; ++j) {
      time[j] = (i + j) * 1000000000ull / rate;
      for (size_t c = 0; c < 27; ++c) channels[c][j] = std::sin((i + j) * 0.001 + c);
    }
    if (!getenv("UNPACED") && (batch > 1 || i % 32 == 0)) std::this_thread::sleep_until(begin + std::chrono::nanoseconds(time[0]));
    auto start  = Clock::now();
    auto result = recorder.Append(0, time.data(), n, columns.data(), columns.size());
    if ((i / batch) % stride == 0) latency.push_back((Clock::now() - start).count());
    if (result == Result::Accepted) accepted += n;
    else if (result != Result::Full) return 2;
  }
  auto submitted = Clock::now();
  auto dropped   = recorder.Dropped(0);
  if (!recorder.Close()) return 3;
  auto done = Clock::now();
  std::sort(latency.begin(), latency.end());
  std::cout << rate << " " << batch << " " << options.deflate << " " << accepted << " " << dropped << " "
            << double(rate * seconds) / std::chrono::duration<double>(submitted - begin).count() << " "
            << accepted / std::chrono::duration<double>(done - begin).count() << " " << latency[latency.size() / 2] << " " << latency[latency.size() * 99 / 100]
            << " " << std::filesystem::file_size(path);
  const auto stats = recorder.Stats();
  std::cout << " " << stats.peakRows << " " << stats.bufferBytes << " " << stats.persistedRows;
  std::cout << std::endl;
  if (stats.persistedRows != accepted || stats.queuedRows || stats.droppedRows != dropped || stats.acceptedRows != accepted) return 4;
}

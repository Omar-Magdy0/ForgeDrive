#pragma once
#include "DaqReceiver.h"
#include "HdfUtil.h"
#include "Ring.h"
#include "util/rtplot/RtPlot.h"
#include <atomic>
#include <future>
#include <memory>
// One receiver thread, one control thread. Publish only after Configure.
class DaqTool {
public:
  class Session;
  using Clock = std::chrono::steady_clock;
  struct Stream {
    std::atomic<uint64_t>         rows{}, missing{}, discontinuities{}, skipped{};
    std::atomic<uint32_t>         rate{};
    std::unique_ptr<RtPlot::Plot> plot;
    bool                          selected[Daq::DaqMaxChannels]{};
  };
  DaqReceiver           registry;
  Stream                streams[Daq::DaqMaxStreams];
  std::atomic<uint64_t> packets{}, errors{}, waiting{}, plotted{};
  Clock::time_point     started;
  bool                  configured{};
  using Convert = float (*)(unsigned, const DaqChannel&, uint32_t);
  static float Physical(unsigned id, const DaqChannel& channel, uint32_t bits);
  explicit DaqTool(size_t displayBatches = 256);
  void                Configure(Convert conversion = Physical);
  void                Receive(const uint8_t* data, size_t size);
  void                Lost();
  void                UpdatePlot();
  bool                Start(std::string path, size_t queueBatches = 8, unsigned deflate = 0);
  bool                Stop();
  void                UpdateRecording();
  bool                Busy() const { return task.valid(); }
  bool                Recording() const { return active; }
  HdfUtil::Statistics Stats();
  std::string         path, error;
  Clock::time_point   recordingStart;
private:
  struct ClockState {
    uint32_t next{}, rate{};
    int64_t  origin{}, ticks{};
    bool     gap{}, displayGap{}, recordingGap{};
  } clocks[Daq::DaqMaxStreams];
  struct Batch {
    size_t  stream, count;
    int64_t times[64];
    float   values[Daq::DaqMaxChannels][64];
    bool    gap;
  };
  std::vector<Batch>  storage;
  Fd::Ring<Batch>     display;
  Convert             convert{};
  std::mutex          mutex;
  HdfUtil::Recorder   recorder;
  std::future<bool>   task;
  bool                active{}, opening{};
  size_t              groups[Daq::DaqMaxStreams]{};
  HdfUtil::Statistics finalStats;
  std::atomic<bool>   failed{};
};

#include "HdfUtil.h"
#include "Ring.h"
#include <H5Cpp.h>
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>
#include <stdexcept>
#include <thread>
namespace HdfUtil {
namespace {
std::mutex hdfMutex;
using H5::PredType;
const PredType* const native[] = {&PredType::NATIVE_INT8,  &PredType::NATIVE_UINT8,  &PredType::NATIVE_INT16, &PredType::NATIVE_UINT16,
                                  &PredType::NATIVE_INT32, &PredType::NATIVE_UINT32, &PredType::NATIVE_INT64, &PredType::NATIVE_UINT64,
                                  &PredType::NATIVE_FLOAT, &PredType::NATIVE_DOUBLE};
const PredType* const disk[]   = {&PredType::STD_I8LE,  &PredType::STD_U8LE,  &PredType::STD_I16LE, &PredType::STD_U16LE,  &PredType::STD_I32LE,
                                  &PredType::STD_U32LE, &PredType::STD_I64LE, &PredType::STD_U64LE, &PredType::IEEE_F32LE, &PredType::IEEE_F64LE};
constexpr size_t      widths[] = {1, 1, 2, 2, 4, 4, 8, 8, 4, 8};
static_assert(std::atomic<uint64_t>::is_always_lock_free);
void CheckName(const std::string& name) {
  if (name.empty() || name == "." || name == ".." || name.find('/') != std::string::npos || name.find('\0') != std::string::npos)
    throw std::invalid_argument("invalid HDF5 name");
}
void StringAttr(H5::H5Object& object, const std::string& name, const std::string& value) {
  CheckName(name);
  if (value.find('\0') != std::string::npos) throw std::invalid_argument("embedded NUL");
  H5::StrType type(PredType::C_S1, H5T_VARIABLE);
  type.setCset(H5T_CSET_UTF8);
  object.createAttribute(name, type, H5::DataSpace(H5S_SCALAR)).write(type, value);
}
void NumberAttr(H5::H5Object& object, const char* name, double value) {
  object.createAttribute(name, PredType::IEEE_F64LE, H5::DataSpace(H5S_SCALAR)).write(PredType::NATIVE_DOUBLE, &value);
}
struct Stream {
  std::vector<size_t>                     types;
  std::vector<H5::DataSet>                datasets;
  H5::Attribute                           dropped;
  std::atomic<uint64_t>                   lost{0};
  hsize_t                                 length = 0;
  std::vector<int64_t>                    times;
  std::unique_ptr<Fd::Ring<int64_t>>      queue;
  std::vector<std::vector<unsigned char>> columns;
  std::chrono::steady_clock::time_point   pendingSince{};
  void                                    Allocate(size_t slots) {
    times.resize(slots);
    queue = std::make_unique<Fd::Ring<int64_t>>(times);
    for (size_t i = 1; i < types.size(); ++i) columns.emplace_back(slots * widths[types[i]]);
  }
  void Copy(int64_t* dest, size_t rows, const int64_t* timeNs, const Column* input, size_t offset) {
    const size_t index = dest - times.data();
    std::memcpy(dest, timeNs + offset, rows * sizeof(int64_t));
    for (size_t i = 0; i < columns.size(); ++i) {
      const size_t width = widths[types[i + 1]];
      std::visit([&](auto ptr) { std::memcpy(columns[i].data() + index * width, ptr + offset, rows * width); }, input[i]);
    }
  }
  void Write(const int64_t* start, size_t rows) {
    const size_t index = start - times.data();
    hsize_t      count = rows, end = length + count;
    if (end <= length || end == H5S_UNLIMITED) throw std::overflow_error("dataset length");
    H5::DataSpace memory(1, &count);
    for (size_t i = 0; i < types.size(); ++i) {
      auto& dataset = datasets[i];
      dataset.extend(&end);
      auto space = dataset.getSpace();
      space.selectHyperslab(H5S_SELECT_SET, &count, &length);
      const void* data = i ? static_cast<const void*>(columns[i - 1].data() + index * widths[types[i]]) : static_cast<const void*>(start);
      dataset.write(data, *native[types[i]], memory, space);
    }
    length = end;
  }
};
} // namespace
struct Recorder::State {
  std::atomic<uint64_t> queued{0}, peak{0}, accepted{0}, persisted{0};
  size_t                bufferBytes = 0, capacity = 0;
  size_t                writeRows;
  std::vector<Stream>   streams;
  H5::H5File            file;
  std::thread           worker;
  std::atomic<bool>     stop{false}, flush{false}, failed{false};
  std::string           message;
  size_t                limit;
  State(const std::string& path, const std::vector<Group>& groups, const Options& options)
      : writeRows(options.chunkRows), streams(groups.size()), limit(options.batchRows) {
    size_t totalWidth = 0;
    for (const auto& group : groups) {
      CheckName(group.name);
      if (group.signals.empty()) throw std::invalid_argument("empty group");
      size_t width = 8;
      for (const auto& signal : group.signals) {
        CheckName(signal.name);
        width += widths[signal.type.index()];
      }
      if (width > SIZE_MAX - totalWidth) throw std::invalid_argument("row width overflow");
      totalWidth += width;
    }
    if (options.queueBytes) {
      const size_t slots = options.queueBytes / totalWidth;
      if (slots <= limit) throw std::invalid_argument("queue budget too small");
      capacity = slots - 1;
    } else {
      if (options.queueBatches > (SIZE_MAX / totalWidth - 1) / limit) throw std::invalid_argument("queue too large");
      capacity = options.queueBatches * limit;
    }
    bufferBytes = (capacity + 1) * totalWidth;
    writeRows   = std::min(capacity, options.chunkRows);
    if (options.chunkRows <= capacity && limit > options.chunkRows) writeRows = (limit / options.chunkRows) * options.chunkRows;
    file = H5::H5File(path, options.overwrite ? H5F_ACC_TRUNC : H5F_ACC_EXCL);
    NumberAttr(file, "schema_version", 1);
    auto metadata = file.createGroup("metadata");
    for (const auto& item : options.metadata) StringAttr(metadata, item.first, item.second);
    auto                  root = file.createGroup("groups");
    hsize_t               zero = 0, maximum = H5S_UNLIMITED, chunk = options.chunkRows;
    H5::DataSpace         space(1, &zero, &maximum);
    H5::DSetCreatPropList properties;
    properties.setChunk(1, &chunk);
    if (options.deflate) properties.setDeflate(options.deflate);
    for (size_t i = 0; i < groups.size(); ++i) {
      const auto& group       = groups[i];
      auto&       stream      = streams[i];
      auto        node        = root.createGroup(group.name);
      stream.dropped          = node.createAttribute("dropped_rows", PredType::STD_U64LE, H5::DataSpace(H5S_SCALAR));
      const uint64_t zeroLost = 0;
      stream.dropped.write(PredType::NATIVE_UINT64, &zeroLost);
      stream.types.push_back(6);
      stream.datasets.push_back(node.createDataSet("time_ns", *disk[6], space, properties));
      auto signals = node.createGroup("signals");
      for (const auto& signal : group.signals) {
        size_t type = signal.type.index();
        stream.types.push_back(type);
        auto dataset = signals.createDataSet(signal.name, *disk[type], space, properties);
        StringAttr(dataset, "unit", signal.unit);
        NumberAttr(dataset, "scale", signal.scale);
        NumberAttr(dataset, "offset", signal.offset);
        stream.datasets.push_back(dataset);
      }
      stream.Allocate(capacity + 1);
    }
    worker = std::thread(&State::Run, this);
  }
  template <class Operation> void Attempt(const char* stage, Operation operation) {
    try {
      operation();
    } catch (const H5::Exception& e) {
      if (!failed) message = std::string(stage) + e.getDetailMsg();
      failed = true;
    } catch (const std::exception& e) {
      if (!failed) message = std::string(stage) + e.what();
      failed = true;
    }
  }
  void Run() {
    while (!failed) {
      const bool draining = stop || flush;
      bool       wrote    = false;
      for (auto& stream : streams) {
        int64_t *first, *second;
        size_t   count, remaining;
        if (!stream.queue->ReadReserve(&first, &count, &second, &remaining)) continue;
        const auto now = std::chrono::steady_clock::now();
        if (stream.pendingSince == std::chrono::steady_clock::time_point{}) stream.pendingSince = now;
        if (!draining && count + remaining < writeRows && now - stream.pendingSince < std::chrono::milliseconds(50)) continue;
        const size_t rows       = std::min(writeRows, count + remaining);
        const size_t contiguous = std::min(rows, count);
        {
          std::lock_guard lock(hdfMutex);
          Attempt("write: ", [&] {
            stream.Write(first, contiguous);
            if (rows > contiguous) stream.Write(second, rows - contiguous);
          });
        }
        if (failed) break;
        queued.fetch_sub(rows);
        stream.queue->ReadCommit(rows);
        persisted.fetch_add(rows);
        stream.pendingSince = {};
        wrote               = true;
      }
      if (wrote) continue;
      if (draining && !queued) {
        if (stop) break;
        std::lock_guard lock(hdfMutex);
        Attempt("flush: ", [&] { file.flush(H5F_SCOPE_GLOBAL); });
        flush = false;
      } else std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    // A failed writer must still wait for the producer to relinquish the loss counters.
    while (!stop) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    std::lock_guard lock(hdfMutex);
    for (auto& stream : streams) {
      const uint64_t lost = stream.lost.load();
      Attempt("finalize: ", [&] { stream.dropped.write(PredType::NATIVE_UINT64, &lost); });
      Attempt("close: ", [&] { stream.dropped.close(); });
      for (auto& dataset : stream.datasets) Attempt("close: ", [&] { dataset.close(); });
    }
    Attempt("finalize: ", [&] { file.flush(H5F_SCOPE_GLOBAL); });
    Attempt("close: ", [&] { file.close(); });
  }
};
Recorder::Recorder() = default;
Recorder::~Recorder() { Close(); }
bool Recorder::Open(const std::string& path, const std::vector<Group>& groups, const Options& options) {
  if (state) return false;
  error.clear();
  finalStats = {};
  if (groups.empty() || !options.batchRows || (!options.queueBytes && !options.queueBatches) || !options.chunkRows || options.deflate > 9 || path.empty() ||
      path.find('\0') != std::string::npos) {
    error = "invalid recording configuration";
    return false;
  }
  std::lock_guard lock(hdfMutex);
  try {
    state = std::make_unique<State>(path, groups, options);
  } catch (const H5::Exception& e) { error = "create: " + e.getDetailMsg(); } catch (const std::exception& e) {
    error = "create: " + std::string(e.what());
  }
  return bool(state);
}
Result Recorder::Append(size_t group, const int64_t* timeNs, size_t rows, const Column* columns, size_t count) noexcept {
  if (!state) return Result::Closed;
  if (state->failed) return Result::Failed;
  if (group >= state->streams.size() || !timeNs || !columns || !rows || rows > state->limit) return Result::Invalid;
  auto& stream = state->streams[group];
  if (count != stream.types.size() - 1) return Result::Invalid;
  for (size_t i = 0; i < count; ++i)
    if (columns[i].index() != stream.types[i + 1] || !std::visit([](auto ptr) { return ptr != nullptr; }, columns[i])) return Result::Invalid;
  int64_t *first, *second;
  size_t   available, remaining;
  if (!stream.queue->WriteReserve(rows, &first, &available, &second, &remaining)) {
    stream.lost += rows;
    return Result::Full;
  }
  stream.Copy(first, available, timeNs, columns, 0);
  if (remaining) stream.Copy(second, remaining, timeNs, columns, available);
  const auto occupancy = state->queued.fetch_add(rows) + rows;
  if (occupancy > state->peak.load()) state->peak.store(occupancy);
  state->accepted.fetch_add(rows);
  stream.queue->WriteCommit(rows);
  return Result::Accepted;
}
bool Recorder::Flush() {
  if (!state) return false;
  state->flush = true;
  while (state->flush && !state->failed) std::this_thread::sleep_for(std::chrono::milliseconds(1));
  return !state->failed;
}
bool Recorder::Close() {
  if (state) {
    state->stop = true;
    state->worker.join();
    finalStats = Stats();
    error      = std::move(state->message);
    std::lock_guard lock(hdfMutex);
    state.reset();
  }
  return error.empty();
}
std::string Recorder::Error() const { return error; }
Statistics  Recorder::Stats() const {
  if (!state) return finalStats;
  Statistics result;
  result.queuedRows    = state->queued.load();
  result.peakRows      = state->peak.load();
  result.acceptedRows  = state->accepted.load();
  result.persistedRows = state->persisted.load();
  for (const auto& stream : state->streams) result.droppedRows += stream.lost.load();
  result.bufferBytes          = state->bufferBytes;
  result.capacityRowsPerGroup = state->capacity;
  return result;
}
uint64_t Recorder::Dropped(size_t group) const { return state && group < state->streams.size() ? state->streams[group].lost.load() : 0; }
} // namespace HdfUtil

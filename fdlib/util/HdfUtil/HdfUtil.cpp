#include "HdfUtil.h"
#include "Ring.h"
#include <H5Cpp.h>
#include <atomic>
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
struct Batch {
  size_t                     group, rows;
  std::vector<unsigned char> data;
};
struct Stream {
  std::vector<size_t>      types;
  std::vector<H5::DataSet> datasets;
  H5::Attribute            dropped;
  uint64_t                 lost   = 0;
  hsize_t                  length = 0;
  void                     Write(const Batch& batch) {
    hsize_t count = batch.rows, end = length + count;
    if (end <= length || end == H5S_UNLIMITED) throw std::overflow_error("dataset length");
    H5::DataSpace memory(1, &count);
    const auto*   source = batch.data.data();
    for (size_t i = 0; i < types.size(); ++i) {
      auto& dataset = datasets[i];
      dataset.extend(&end);
      auto space = dataset.getSpace();
      space.selectHyperslab(H5S_SELECT_SET, &count, &length);
      dataset.write(source, *native[types[i]], memory, space);
      source += count * widths[types[i]];
    }
    length = end;
  }
};
} // namespace
struct Recorder::State {
  std::vector<Batch>  slots;
  Fd::Ring<Batch>     queue;
  std::vector<Stream> streams;
  H5::H5File          file;
  std::thread         worker;
  std::atomic<bool>   stop{false}, flush{false}, failed{false};
  std::string         message;
  size_t              limit;
  State(const std::string& path, const std::vector<Group>& groups, const Options& options)
      : slots(options.queueBatches + 1), queue(slots), streams(groups.size()), limit(options.batchRows) {
    size_t maxWidth = 0;
    for (const auto& group : groups) {
      CheckName(group.name);
      if (group.signals.empty()) throw std::invalid_argument("empty group");
      size_t width = 8;
      for (const auto& signal : group.signals) {
        CheckName(signal.name);
        width += widths[signal.type.index()];
      }
      maxWidth = std::max(maxWidth, width);
    }
    if (limit > SIZE_MAX / maxWidth) throw std::invalid_argument("batch too large");
    for (auto& slot : slots) slot.data.resize(limit * maxWidth);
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
      const auto& group  = groups[i];
      auto&       stream = streams[i];
      auto        node   = root.createGroup(group.name);
      stream.dropped     = node.createAttribute("dropped_rows", PredType::STD_U64LE, H5::DataSpace(H5S_SCALAR));
      stream.dropped.write(PredType::NATIVE_UINT64, &stream.lost);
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
    }
    worker = std::thread(&State::Run, this);
  }
  template <class Operation> void Attempt(const char* stage, Operation operation) {
    try {
      operation();
    } catch (const H5::Exception& e) {
      if (!failed) message = std::string(stage) + e.getDetailMsg();
      failed  = true;
    } catch (const std::exception& e) {
      if (!failed) message = std::string(stage) + e.what();
      failed  = true;
    }
  }
  void Run() {
    while (!failed) {
      Batch *batch, *next;
      size_t count, remaining;
      if (queue.ReadReserve(&batch, &count, &next, &remaining)) {
        std::lock_guard lock(hdfMutex);
        Attempt("write: ", [&] { streams[batch->group].Write(*batch); });
        queue.ReadCommit(1);
      } else if (stop) {
        if (queue.Empty()) break;
      } else if (flush && queue.Empty()) {
        std::lock_guard lock(hdfMutex);
        Attempt("flush: ", [&] { file.flush(H5F_SCOPE_GLOBAL); });
        flush = false;
      } else std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    // A failed writer must still wait for the producer to relinquish the loss counters.
    while (!stop) std::this_thread::sleep_for(std::chrono::milliseconds(1));
    std::lock_guard lock(hdfMutex);
    for (auto& stream : streams) {
      Attempt("finalize: ", [&] { stream.dropped.write(PredType::NATIVE_UINT64, &stream.lost); });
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
  if (groups.empty() || !options.batchRows || !options.queueBatches || options.queueBatches == SIZE_MAX || !options.chunkRows || options.deflate > 9 ||
      path.empty() || path.find('\0') != std::string::npos) {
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
  Batch *batch, *next;
  size_t available, remaining;
  if (!state->queue.WriteReserve(1, &batch, &available, &next, &remaining)) {
    stream.lost += rows;
    return Result::Full;
  }
  batch->group = group;
  batch->rows  = rows;
  auto* dest   = batch->data.data();
  std::memcpy(dest, timeNs, rows * sizeof(int64_t));
  dest += rows * sizeof(int64_t);
  for (size_t i = 0; i < count; ++i) {
    size_t bytes = rows * widths[stream.types[i + 1]];
    std::visit([&](auto ptr) { std::memcpy(dest, ptr, bytes); }, columns[i]);
    dest += bytes;
  }
  state->queue.WriteCommit(1);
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
    error = std::move(state->message);
    std::lock_guard lock(hdfMutex);
    state.reset();
  }
  return error.empty();
}
std::string Recorder::Error() const { return error; }
uint64_t    Recorder::Dropped(size_t group) const { return state && group < state->streams.size() ? state->streams[group].lost : 0; }
} // namespace HdfUtil

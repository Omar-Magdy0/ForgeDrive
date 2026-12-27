#pragma once
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <variant>
#include <vector>
namespace HdfUtil {
using Column = std::variant<const int8_t*, const uint8_t*, const int16_t*, const uint16_t*, const int32_t*, const uint32_t*, const int64_t*, const uint64_t*,
                            const float*, const double*>;
struct Signal {
  std::string name;
  std::string unit;
  Column      type;
  double      scale  = 1;
  double      offset = 0;
};
struct Group {
  std::string         name;
  std::vector<Signal> signals;
};
struct Options {
  size_t                             chunkRows    = 1024;
  unsigned                           deflate      = 0;
  size_t                             batchRows    = 1024;
  size_t                             queueBatches = 8;
  std::map<std::string, std::string> metadata;
  bool                               overwrite = false;
};
enum class Result { Accepted, Invalid, Full, Failed, Closed };
class Recorder {
public:
  Recorder();
  ~Recorder();
  bool        Open(const std::string& path, const std::vector<Group>& groups, const Options& options = {});
  Result      Append(size_t group, const int64_t* timeNs, size_t rows, const Column* columns, size_t count) noexcept;
  bool        Flush();
  bool        Close();
  std::string Error() const;
  uint64_t    Dropped(size_t group) const;
private:
  struct State;
  std::unique_ptr<State> state;
  std::string            error;
};
} // namespace HdfUtil

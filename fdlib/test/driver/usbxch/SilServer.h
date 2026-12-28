#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <string>

namespace asio {
struct error_code {};
}
constexpr uint16_t SilServerPort_Usbxch = 5001;

class SilServer {
public:
  std::string input;
  size_t offset = 0;
  size_t limit = SIZE_MAX;

  static SilServer& Instance() {
    static SilServer server;
    return server;
  }
  bool RegisterPort(uint16_t) { return true; }
  bool Connected(uint16_t) const { return true; }
  bool Write(uint16_t, const uint8_t*, size_t, size_t&) { return false; }
  size_t ReadAvailable(uint16_t) const { return input.size() - offset; }
  size_t Read(uint16_t port, uint8_t* data, size_t length, asio::error_code&) {
    const size_t count = std::min({length, limit, ReadAvailable(port)});
    std::memcpy(data, input.data() + offset, count);
    offset += count;
    return count;
  }
};

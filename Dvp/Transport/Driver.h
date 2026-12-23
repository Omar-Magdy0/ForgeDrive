#pragma once
#include "Dvp.h"
namespace Dvp {
template <class Driver, uint32_t (*NowMs)()> class DriverTransport {
  inline static uint32_t capacity;
  inline static uint32_t lastTx_ms;
public:
  static void Init() {
    Driver::Init();
    capacity = Driver::WriteAvailable();
  }
  static bool Read(char& byte, bool active) {
    for (;;) {
      Driver::Update();
      if (active && (!Driver::Connected() || NowMs() - lastTx_ms >= 120000U)) return false;
      if (Driver::Connected() && Driver::Read(reinterpret_cast<unsigned char*>(&byte), 1) == 1) return true;
    }
  }
  static size_t Write(const char* data, size_t size) {
    const uint32_t start_ms = NowMs();
    while (Driver::Connected() && NowMs() - start_ms < 1000U) {
      Driver::Update();
      const size_t available = Driver::WriteAvailable();
      if (!available) continue;
      const size_t sent = Driver::Write(reinterpret_cast<const unsigned char*>(data), size < available ? size : available);
      if (!sent) continue;
      Driver::Flush();
      // A queued write still needs servicing, including the terminal frame.
      while (Driver::WriteAvailable() != capacity) {
        if (!Driver::Connected() || NowMs() - start_ms >= 1000U) return 0;
        Driver::Update();
      }
      lastTx_ms = NowMs();
      return sent;
    }
    return 0;
  }
};
} // namespace Dvp

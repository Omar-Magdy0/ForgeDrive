#include "Driver.h"
#include <cstdlib>
namespace {
uint32_t tick_ms = UINT32_MAX - 5;
struct FakeDriver {
  inline static bool connected, ready, pending, stalled;
  static void        Init() { connected = true; }
  static bool        Connected() { return connected; }
  static void        Update() {
    ++tick_ms;
    if (!stalled) pending = false;
  }
  static uint32_t WriteAvailable() { return pending ? 0 : 4; }
  static uint32_t Write(const unsigned char*, uint32_t count) {
    pending = true;
    return count;
  }
  static void     Flush() { ready = true; }
  static uint32_t Read(unsigned char* data, uint32_t) {
    if (!ready) return 0;
    *data = 'S';
    ready = false;
    return 1;
  }
};
} // namespace
uint32_t NowMs() { return tick_ms; }
int      main() {
  using Link = Dvp::DriverTransport<FakeDriver, NowMs>;
  Link::Init();
  char byte;
  if (Link::Write("READY\n", 6) != 4 || FakeDriver::pending) return EXIT_FAILURE;
  if (!Link::Read(byte, true) || byte != 'S') return EXIT_FAILURE;
  if (Link::Read(byte, true)) return EXIT_FAILURE;
  FakeDriver::stalled = true;
  if (Link::Write("END\n", 4) != 0) return EXIT_FAILURE;
  FakeDriver::connected = false;
  if (Link::Read(byte, true) || Link::Write("END\n", 4) != 0) return EXIT_FAILURE;
  return EXIT_SUCCESS;
}

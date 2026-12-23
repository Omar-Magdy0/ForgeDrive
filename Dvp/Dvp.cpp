#include "Dvp.h"
#include "Drv.h"
#include DVP_TRANSPORT_HEADER
#include <string.h>
namespace {
constexpr size_t Capacity = 64;
Dvp::Result      Command(bool active) {
  char   line[Capacity];
  size_t used  = 0;
  bool   valid = true;
  for (;;) {
    char byte;
    if (!Dvp::Transport::Read(byte, active)) return Dvp::Result::Error;
    if (byte == '\n') {
      line[used] = 0;
      if (!valid) return Dvp::Result::Error;
      if (active && strcmp(line, "ABORT") == 0) return Dvp::Result::Abort;
      return strcmp(line, active ? "STEP" : "START") == 0 ? Dvp::Result::Next : Dvp::Result::Error;
    }
    if (byte < ' ' || byte > '~' || used == Capacity - 1) valid = false;
    else line[used++] = byte;
  }
}
bool WriteAll(const char* data, size_t size) {
  while (size) {
    const size_t sent = Dvp::Transport::Write(data, size);
    if (!sent || sent > size) return false;
    size -= sent;
    data += sent;
  }
  return true;
}
} // namespace
namespace Dvp {
bool Send(const char* message) {
  size_t size = 0;
  while (message[size]) {
    if (size == Capacity - 1 || message[size] < ' ' || message[size] > '~') return false;
    ++size;
  }
  if (!size) return false;
  char frame[Capacity];
  memcpy(frame, message, size);
  frame[size] = '\n';
  return WriteAll(frame, size + 1);
}
bool Sample(const char* range, uint32_t value) {
  char  line[Capacity];
  char* end = line + Capacity;
  *--end    = 0;
  do {
    *--end  = '0' + value % 10;
    value  /= 10;
  } while (value);
  *--end            = ' ';
  const size_t size = strlen(range);
  if (size > static_cast<size_t>(end - line)) return false;
  memcpy(end - size, range, size);
  return Send(end - size);
}
Result WaitNext() {
  if (!Send("READY")) return Result::Error;
  return Command(true);
}
} // namespace Dvp
void       FdDrv_OnMillisecond() { FdDrv_IncTick(); }
static int Session() {
  using namespace Dvp;
  Transport::Init();
  if (Command(false) != Result::Next) {
    Send("ERROR Expected START");
    return 1;
  }
  const Result result = Send("BEGIN " DVP_CODE) ? Run() : Result::Error;
  if (result == Result::Abort) Send("ABORTED");
  else if (result == Result::Error) Send("ERROR Procedure failed");
  else if (Send("END")) return 0;
  return 1;
}
int main() {
  FdDrv_Init(&DRV);
  FdDrv_CCntInit();
  FdDrv_TickInit();
  const bool started = FdDrv_PeriodicStart();
  const int  result  = started ? Session() : 1;
  if (started) FdDrv_PeriodicStop();
  FdDrv_TickDeinit();
  return result;
}

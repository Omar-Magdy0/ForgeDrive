#include "Dvp.h"
#include "Usbxch.h"
Dvp::Result Dvp::Run() {
  // Exercise both directions without a second owner of the USB FS endpoints.
  const uint32_t capacity = Fd::Link::WriteAvailable();
  if (!Send("CASE Control link") || !Sample("RANGE Connected 1 1 bool", Fd::Link::Connected())) return Result::Error;
  const Result result = WaitNext();
  if (result != Result::Next) return result;
  constexpr char marker[] = "CASE 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuv";
  static_assert(sizeof(marker) == 64);
  if (!Send(marker) || !Send("EXPECT Received exact 64-byte frame") ||
      !Sample("RANGE TXRestored 1 1 bool", capacity > 0 && Fd::Link::WriteAvailable() == capacity))
    return Result::Error;
  return WaitNext();
}

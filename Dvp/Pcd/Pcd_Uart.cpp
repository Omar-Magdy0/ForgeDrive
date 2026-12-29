#include "Drv.h"
#include "Dvp.h"
#include "Uart.h"
PcdInfo PcdInit() { return {"Uart", 1}; }
void    PcdCommand(uint32_t) { ERR("Unknown command"); }
void    PcdDeinit() {}
void    PcdLoop(uint32_t idx) {
  if (idx != 1 || !TEST("Loopback")) return;
  EXPECTED("errors", uint32_t(0));
  EEND();
  const bool initialized = Fd::Dut::Init();
  uint32_t   errors      = !initialized;
  for (unsigned pass = 0; pass < 32 && !errors; ++pass) {
    unsigned char  tx[97], rx[97];
    const unsigned count = pass % 2 ? sizeof(tx) : 3;
    for (unsigned i = 0; i < count; ++i) tx[i] = pass + i;
    errors                  += Fd::Dut::Write(tx, count) != count;
    unsigned       received  = 0;
    const uint32_t start     = FdDrv_TickMs();
    while (received < count && FdDrv_TickMs() - start < 1000) {
      Fd::Dut::Update();
      received += Fd::Dut::Read(rx + received, count - received);
    }
    errors += received != count || memcmp(tx, rx, count) != 0;
    errors += Fd::Dut::Errors();
  }
  if (initialized) Fd::Dut::Deinit();
  REPORT(1, errors);
  REND();
}

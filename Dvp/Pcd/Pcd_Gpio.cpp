#include "Dvp.h"
#include "Gpio.h"

namespace {
uint32_t both;
uint32_t rising;
uint32_t falling;

void DriveLevel(bool high) {
  Fd::Drive::Write(high);
#ifdef FDDRV_PLATFORM_HOST
  Fd::Dut::Input(high);
  Fd::Rise::Input(high);
  Fd::Fall::Input(high);
#endif
}
}

void FdGpioInst_Event(Dut, OnChange)() { ++both; }
void FdGpioInst_Event(Rise, OnChange)() { ++rising; }
void FdGpioInst_Event(Fall, OnChange)() { ++falling; }

PcdInfo PcdInit() { return {"Gpio", 2}; }
void PcdCommand(uint32_t) { ERR("Unknown command"); }
void PcdDeinit() {
  Fd::Dut::Deinit();
  Fd::Rise::Deinit();
  Fd::Fall::Deinit();
  Fd::Drive::Deinit();
}

void PcdLoop(uint32_t idx) {
  if (idx == 1 && TEST("Levels")) {
    EXPECTED("errors", uint32_t(0));
    EEND();
    PcdDeinit();
    Fd::Drive::Init();
    uint32_t errors = !Fd::Drive::Read();
    errors += !Fd::Drive::Clear() || Fd::Drive::Read();
    errors += !Fd::Drive::Set() || !Fd::Drive::Read();
    errors += !Fd::Drive::Toggle() || Fd::Drive::Read();
    errors += !Fd::Drive::Write(true) || !Fd::Drive::Read();
    errors += Fd::Dut::Write(false) || Fd::Drive::ChangeEvent(true);
    DriveLevel(false);
    REPORT(1, errors);
    REND();
  } else if (idx == 2 && TEST("Edges")) {
    EXPECTED("errors", uint32_t(0));
    EXPECTED("both", uint32_t(2));
    EXPECTED("rising", uint32_t(1));
    EXPECTED("falling", uint32_t(1));
    EEND();
    both = rising = falling = 0;
    Fd::Dut::Init();
    Fd::Rise::Init();
    Fd::Fall::Init();
    uint32_t errors = Fd::Dut::Read() || Fd::Rise::Read() || Fd::Fall::Read();
    DriveLevel(true);
    DriveLevel(true);
    errors += !Fd::Dut::Read() || !Fd::Rise::Read() || !Fd::Fall::Read();
    DriveLevel(false);
    errors += Fd::Dut::Read() || Fd::Rise::Read() || Fd::Fall::Read();
    Fd::Dut::ChangeEvent(false);
    Fd::Rise::ChangeEvent(false);
    Fd::Fall::ChangeEvent(false);
    DriveLevel(true);
    Fd::Dut::ChangeEvent(true);
    Fd::Rise::ChangeEvent(true);
    Fd::Fall::ChangeEvent(true);
    DriveLevel(true);
    PcdDeinit();
    REPORT(1, errors);
    REPORT(2, both);
    REPORT(3, rising);
    REPORT(4, falling);
    REND();
  }
}

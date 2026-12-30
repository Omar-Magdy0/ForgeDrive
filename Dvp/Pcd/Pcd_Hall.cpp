#include "Dvp.h"
#include "Hall.h"

namespace {
uint32_t events;
uint32_t errors;
uint32_t commutations;
uint8_t last;
constexpr uint8_t sequence[] = {1, 5, 4, 6, 2, 3, 1, 3, 2, 6, 4, 5, 1, 0, 7, 1};
}

void FdHallInst_Event(Dut, OnChange)(uint8_t previous, uint8_t current, uint32_t elapsedUs) {
  if (!events) errors += elapsedUs != FdHall_UnknownInterval;
#ifndef FDDRV_PLATFORM_HOST
  else errors += elapsedUs < 9900 || elapsedUs > 10100;
#endif
  errors += previous != last || current == previous;
  errors += events >= sizeof(sequence) - 1 || current != sequence[events + 1];
  last = current;
  ++events;
}

void FdHallInst_Event(Dut, OnCommutation)() { ++commutations; }

PcdInfo PcdInit() { return {"Hall", 2}; }
void PcdCommand(uint32_t) { ERR("Unknown command"); }
void PcdDeinit() { Fd::Dut::Deinit(); }

void PcdLoop(uint32_t idx) {
  if (idx == 1 && TEST("Arm")) {
    EXPECTED("initial", uint32_t(1));
    EEND();
    Fd::Dut::Deinit();
#ifdef FDDRV_PLATFORM_HOST
    Fd::Dut::Input(1);
#endif
    events = errors = commutations = 0;
    last = Fd::Dut::Read();
    Fd::Dut::Init();
#ifndef FDDRV_PLATFORM_HOST
    Fd::Dut::SetDelay(1000);
#endif
    REPORT(1, uint32_t(Fd::Dut::Read()));
    REND();
  } else if (idx == 2 && TEST("Transitions")) {
    EXPECTED("errors", uint32_t(0));
    EXPECTED("events", uint32_t(sizeof(sequence) - 1));
    EEND();
#ifdef FDDRV_PLATFORM_HOST
    for (auto state : sequence) {
      Fd::Dut::Input(state);
      Fd::Dut::Input(state);
      errors += Fd::Dut::Read() != state;
    }
#endif
    Fd::Dut::ChangeEvent(false);
    errors += Fd::Dut::Read() != 1;
#ifdef FDDRV_PLATFORM_HOST
    Fd::Dut::Input(2);
    errors += Fd::Dut::Read() != 2;
    Fd::Dut::ChangeEvent(true);
    Fd::Dut::Input(2);
    Fd::Dut::Deinit();
#endif
#ifndef FDDRV_PLATFORM_HOST
    errors += commutations != events;
#endif
    REPORT(1, errors);
    REPORT(2, events);
    REND();
  }
}

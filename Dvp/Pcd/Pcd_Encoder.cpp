#include "Dvp.h"
#include "Encoder.h"

namespace {
uint32_t events;
uint32_t indexPosition;
}

void FdEncoderInst_Event(Dut, OnIndex)(uint16_t position) {
  indexPosition = position;
  ++events;
}

PcdInfo PcdInit() { return {"Encoder", 3}; }
void PcdCommand(uint32_t) { ERR("Unknown command"); }
void PcdDeinit() { Fd::Dut::Deinit(); }

void PcdLoop(uint32_t idx) {
  if (idx == 1 && TEST("Arm")) {
    EXPECTED("errors", uint32_t(0));
    EEND();
    Fd::Dut::Deinit();
    events = indexPosition = 0;
    Fd::Dut::Init();
    uint32_t errors = Fd::Dut::Read() != 0;
    Fd::Dut::Reference(65534);
    errors += Fd::Dut::Read() != 65534;
    REPORT(1, errors);
    REND();
  } else if (idx == 2 && TEST("Forward")) {
    EXPECTED("position", uint32_t(2));
    EXPECTED("index", uint32_t(2));
    EEND();
#ifdef FDDRV_PLATFORM_HOST
    Fd::Dut::Move(4);
    Fd::Dut::Index();
#endif
    Fd::Dut::IndexEvent(false);
    REPORT(1, uint32_t(Fd::Dut::Read()));
    REPORT(2, indexPosition);
    REND();
  } else if (idx == 3 && TEST("Reverse")) {
    EXPECTED("position", uint32_t(65534));
    EXPECTED("events", uint32_t(1));
    EXPECTED("zero", uint32_t(0));
    EEND();
#ifdef FDDRV_PLATFORM_HOST
    Fd::Dut::Move(-4);
    Fd::Dut::Index();
#endif
    REPORT(1, uint32_t(Fd::Dut::Read()));
    REPORT(2, events);
    Fd::Dut::Reference(0);
    REPORT(3, uint32_t(Fd::Dut::Read()));
    Fd::Dut::Deinit();
    REND();
  }
}

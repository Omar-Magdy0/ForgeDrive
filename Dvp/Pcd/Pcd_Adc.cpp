#include "Dvp.h"
#include "Adc.h"

PcdInfo PcdInit() { return {"Adc", 2}; }
void PcdCommand(uint32_t) { ERR("Unknown command"); }
void PcdDeinit() {}

void PcdLoop(uint32_t idx) {
  if (idx == 1) {
    if (!TEST("Conversion")) return;
    EXPECTED("errors", uint32_t(0));
    EEND();
    uint32_t errors = DRV.adcRefVlt <= 0 || DRV.adc2Vlt != DRV.adcRefVlt / 4095.0f;
    constexpr uint16_t codes[] = {0, 2048, 4095};
    for (uint16_t code : codes) {
      errors += FdDrv_AdcVolts(code) != code * (DRV.adcRefVlt / 4095.0f);
    }
    REPORT(1, errors);
    REND();
  } else if (idx == 2 && TEST("Sampling")) {
    EXPECTED("errors", uint32_t(0));
    EEND();
    uint32_t errors = 0;
    for (unsigned pass = 0; pass < 2; ++pass) {
      float volts = -1;
#ifdef FDDRV_PLATFORM_HOST
      const uint16_t codes[] = {uint16_t(pass ? 4095 : 0), 2048, uint16_t(pass ? 0 : 4095)};
      for (unsigned i = 0; i < 3; ++i) errors += !Fd::Dut::Input(i, codes[i]);
#endif
      if (!Fd::Dut::Trigger()) {
        ++errors;
        break;
      }
      errors += Fd::Dut::Trigger() || Fd::Dut::Read(0, &volts) || volts != -1;
      errors += Fd::Dut::Wait(0) || Fd::Dut::Complete();
      if (!Fd::Dut::Wait(100000)) {
        ++errors;
        break;
      }
      for (unsigned i = 0; i < 3; ++i) {
        errors += !Fd::Dut::Read(i, &volts) || volts < 0 || volts > DRV.adcRefVlt + 0.000001f;
#ifdef FDDRV_PLATFORM_HOST
        errors += volts != FdDrv_AdcVolts(codes[i]);
#endif
      }
    }
    REPORT(1, errors);
    REND();
  }
}

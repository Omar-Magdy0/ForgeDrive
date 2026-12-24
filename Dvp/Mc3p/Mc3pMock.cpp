#include "Mc3p.h"
#include <cstdio>
FdMc3pHandle Bridge{};
void         PrvMc3p_Bridge_HwInit(FdMc3pHandle* h) { std::fprintf(stderr, "MC3P init %lu Hz\n", static_cast<unsigned long>(h->config.pwm_hz)); }
void         PrvMc3p_Bridge_OffsetCalib(FdMc3pHandle*) { std::fputs("MC3P calibration unavailable\n", stderr); }
void         PrvMc3p_Bridge_SectorUpdate(FdMc3pHandle* h, FdMc3pSector sector) {
  h->mode       = FdMc3p_Sector2Mode(sector);
  h->sectorLast = sector;
  std::fprintf(stderr, "MC3P sector %d\n", sector);
}
void FdMc3p_Bridge_WritePhaseState(FdMc3pHandle*, FdMc3pPhaseState u, FdMc3pPhaseState v, FdMc3pPhaseState w) {
  std::fprintf(stderr, "MC3P state %d %d %d\n", u, v, w);
}
void FdMc3p_Bridge_WritePhaseDuty(FdMc3pHandle*, int16_t u, int16_t v, int16_t w) { std::fprintf(stderr, "MC3P duty %d %d %d\n", u, v, w); }

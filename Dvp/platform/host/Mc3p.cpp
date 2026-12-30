#include "Mc3p.h"
#include "Dvp.h"
#include "SilTick.h"
FdMc3pHandle Dut{};
namespace {
struct Samples {
  int32_t bus = 2048, u = 512, v = 1024, w = 1536, cu = 2304, cw = 1920, temp = 1000, pot = 3000;
};
Samples          samples;
FdMc3pPhaseState states[3];
int16_t          duties[3];
uint64_t         generation;
uint32_t         period_ns;
bool             running;
bool             faulted;
void             Schedule(uint64_t session) {
  const auto hz = Dut.config.pwm_hz;
  if (!hz || hz > 1000000000U) return;
  const auto delay_ns = 1000000000U / hz;
  SilTick::Instance().RegisterEvent(delay_ns, [session, delay_ns] {
    Fd::AtomicGuard guard;
    if (session != generation) return;
    period_ns = delay_ns;
    FdMc3p_Dut_OnSyncScan();
    Schedule(session);
  });
}
int16_t Convert(const FdMc3pHandle* h, FdMc3pSync channel, int32_t raw) {
  const auto& scale = h->syncScale[channel];
  return FdMc3p_SaturateQ15((scale[0] * (raw - scale[1])) >> FDMC3P_ADCRES);
}
} // namespace
void ResetMock() {
  Fd::AtomicGuard guard;
  running = false;
  faulted = false;
  ++generation;
  samples = {};
}
void PcdCommand(uint32_t num) {
  if (num != 5) return ERR("Unknown command");
  Samples    next = samples;
  bool       seen[8]{};
  const char keys[]   = "BUVWACTP";
  int32_t*   values[] = {&next.bus, &next.u, &next.v, &next.w, &next.cu, &next.cw, &next.temp, &next.pot};
  if (!argc) return ERR("Invalid sample");
  for (size_t i = 0; i < argc; ++i) {
    size_t index = 0;
    while (index < 8 && keys[index] != arg[i].p) ++index;
    int32_t raw;
    if (index == 8 || seen[index] || !ParseInt32(arg[i].val, raw) || raw < 0 || raw >= (1 << FDMC3P_ADCRES)) return ERR("Invalid sample");
    seen[index]    = true;
    *values[index] = raw;
  }
  samples = next;
  WriteStatus();
}
void PrvMc3p_Dut_HwInit(FdMc3pHandle* h) {
  Fd::AtomicGuard guard;
  h->dtcState = 0;
  faulted = false;
  FdMc3p_Dut_WriteFloat(h);
  running = true;
  Schedule(++generation);
}
void PrvMc3p_Dut_OffsetCalib(FdMc3pHandle* h) {
  h->syncScale[FdMc3pSync_CsU][1] = samples.cu;
  h->syncScale[FdMc3pSync_CsW][1] = samples.cw;
}
void FdMc3p_Dut_ReconfigurePwm(FdMc3pHandle* h) {
  Fd::AtomicGuard guard;
  h->minDuty = h->config.minDuty * INT16_MAX;
  h->maxDuty = h->config.maxDuty * INT16_MAX;
  PrvMc3p_DtcUpdateComp(h);
  if (running) Schedule(++generation);
}
void FdMc3p_Dut_BgStartConv(FdMc3pHandle* h) {
  h->bgData[0] = samples.temp;
  h->bgData[1] = samples.pot;
  FdMc3p_Dut_OnBgScan();
}
void FdMc3p_Dut_WritePhaseState(FdMc3pHandle*, FdMc3pPhaseState u, FdMc3pPhaseState v, FdMc3pPhaseState w) {
  states[0] = faulted ? FdMc3pPhaseState_Float : u;
  states[1] = faulted ? FdMc3pPhaseState_Float : v;
  states[2] = faulted ? FdMc3pPhaseState_Float : w;
}
void FdMc3p_Dut_WritePhaseDuty(FdMc3pHandle* h, int16_t u, int16_t v, int16_t w) {
  if (faulted) {
    duties[0] = 0;
    duties[1] = 0;
    duties[2] = 0;
    return;
  }
  const int16_t requested[] = {u, v, w};
  for (unsigned i = 0; i < 3; ++i) duties[i] = MC3P_SATURATE(requested[i], h->minDuty, h->maxDuty);
}
void FdMc3p_Dut_SwFault(FdMc3pHandle* h) {
  Fd::AtomicGuard guard;
  faulted = true;
  h->dutyU = 0;
  h->dutyV = 0;
  h->dutyW = 0;
  h->sectorLast = FdMc3pSector_Float;
  h->mode = FdMc3pMode_None;
  states[0] = FdMc3pPhaseState_Float;
  states[1] = FdMc3pPhaseState_Float;
  states[2] = FdMc3pPhaseState_Float;
  duties[0] = 0;
  duties[1] = 0;
  duties[2] = 0;
}
void ReportPwm() {
  uint32_t period;
  {
    Fd::AtomicGuard guard;
    period = period_ns;
  }
  REPORT(1, period ? uint32_t(1000000000U / period) : uint32_t(0));
  for (unsigned i = 0; i < 3; ++i) {
    const float duty = states[i] == FdMc3pPhaseState_HPwm ? duties[i] * (100.0f / 32768.0f) : 0.0f;
    REPORT(i + 2, duty);
  }
}
void ReportOutputs(uint32_t idx, const FdMc3pPhaseState* expected, int16_t u, int16_t v, int16_t w) {
  const bool matches = states[0] == expected[0] && states[1] == expected[1] && states[2] == expected[2] &&
                       duties[0] == u && duties[1] == v && duties[2] == w;
  REPORT(idx, int32_t(matches));
}
void PrvMc3p_Dut_SectorUpdate(FdMc3pHandle* h, FdMc3pSector sector) {
  h->sectorLast = sector;
  h->mode       = FdMc3p_Sector2Mode(sector);
  if (h->mode == FdMc3pMode_Trap) {
    const auto& phase = trap_table[sector - FdMc3pSector_Trap1].phase_state;
    FdMc3p_Dut_WritePhaseState(h, phase[0], phase[1], phase[2]);
  } else {
    const auto state = h->mode == FdMc3pMode_Svm ? FdMc3pPhaseState_Comp : FdMc3pPhaseState_Float;
    FdMc3p_Dut_WritePhaseState(h, state, state, state);
  }
}
void FdMc3p_Dut_ReadSync(FdMc3pHandle* h, void* data) {
  const auto bus = Convert(h, FdMc3pSync_VsBus, samples.bus);
  const auto u   = Convert(h, FdMc3pSync_CsU, samples.cu);
  const auto w   = Convert(h, FdMc3pSync_CsW, samples.cw);
  if (h->mode == FdMc3pMode_Svm) {
    auto& scan = *static_cast<FdMc3pSvmData*>(data);
    scan       = {bus, u, FdMc3p_SaturateQ15(-u - w), w};
    PrvMc3p_DtcUpdatePolarity(h, u, 0);
    PrvMc3p_DtcUpdatePolarity(h, scan.cV_Q15, 1);
    PrvMc3p_DtcUpdatePolarity(h, w, 2);
  } else if (h->mode == FdMc3pMode_Trap) {
    auto&         scan  = *static_cast<FdMc3pTrapData*>(data);
    const auto&   phase = trap_table[h->sectorLast - FdMc3pSector_Trap1].phase_state;
    const int32_t raw[] = {samples.u, samples.v, samples.w};
    scan.vBus_Q15       = bus;
    for (unsigned i = 0; i < 3; ++i)
      if (phase[i] == FdMc3pPhaseState_Float) scan.vBemf_Q15 = Convert(h, static_cast<FdMc3pSync>(FdMc3pSync_VsU + i), raw[i]);
    // Two inline sensors measure U and W. Prefer the low-side phase.
    if (phase[0] == FdMc3pPhaseState_LOn) scan.cBus_Q15 = FdMc3p_SaturateQ15(-u);
    else if (phase[2] == FdMc3pPhaseState_LOn) scan.cBus_Q15 = FdMc3p_SaturateQ15(-w);
    else scan.cBus_Q15 = phase[0] == FdMc3pPhaseState_Comp ? u : w;
    PrvMc3p_DtcUpdatePolarity(h, scan.cBus_Q15, 3);
  }
}

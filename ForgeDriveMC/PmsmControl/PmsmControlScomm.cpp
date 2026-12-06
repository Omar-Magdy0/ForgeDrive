#include "Mc3p.h"
#include "PmsmControl.h"
#include "PmsmControlTypes.h"
#include "fdmc.pb.h"
#include "qmath.h"
#include "trig.h"
#include <cstdint>
// Builds upon FOC to run, tune and identify parameters
void PmsmControl::ScommOnEnter(McMode prev_mct) {
  FocOnEnter(prev_mct);
  state.eTheta_Q15 = 0;
  scommState.pc    = 0;
  control.elecMode = ElecMode_Voltage;
  if (!PushTask(&PmsmControl::ScommTask)) {
    state.fault    |= PmsmFault_TaskStack;
    control.mcMode  = McMode_Idle;
  }
}
void PmsmControl::ScommInit() {}
void PmsmControl::ScommOnExit() {}
void PmsmControl::ScommXmcLoop() {}
void PmsmControl::ScommPwmLoop() {
  int16_t sin, cos;
  Fd::SinCos_Q15(scommState.hfiTheta_Q15, sin, cos);
  int16_t vHfi_Q15 = ((int32_t)scommState.hfi_Q15 * sin) >> 15;
  focState.dSp_Q15 = scommState.dDc_Q15 + (scommState.hfiAxisD ? vHfi_Q15 : 0);
  focState.qSp_Q15 = (scommState.hfiAxisD ? 0 : vHfi_Q15);
  FocPwmLoop();
  if (scommState.sampleCnt) { // Heterodyning
    int16_t curr       = scommState.hfiAxisD ? focState.cD_Q15 : focState.cQ_Q15;
    scommState.acc[0] += (int32_t)curr * scommState.sin_Q15;
    scommState.acc[1] += (int32_t)curr * scommState.cos_Q15;
    scommState.sampleCnt--;
  }
  scommState.hfiTheta_Q15 += scommState.hfiOmegaRpt;
  scommState.sin_Q15       = sin;
  scommState.cos_Q15       = cos;
}
void PmsmControl::ScommTask() { // Go step by step into identification process...
                                // First Identify DC resistance
  auto&          s       = scommState;
  auto&          c       = scommCfg;
  const uint32_t samples = (uint32_t)c.sampleCycles * c.hfiN;
  const int16_t  dc      = f2vs(c.dcVinj);
  const int16_t  hfi     = f2vs(c.hfiVinj);
  const int16_t  rpt     = Fd::FToQ15(1.0f / c.hfiN);
  const float    omega   = 2.0f * Fd::Pi * mc3p.config.pwm_hz * Fd::Q15ToF(rpt);
  const float    cNorm   = (double)FDMC3P_CS_SCALE / ((double)samples * (1UL << 30));
  auto           inject  = [this, &s](int16_t dc, int16_t hfi, float hfi_theta, int16_t rpt, bool axisD) {
    state.eTheta_Q15 = 0;
    s.acc[0]         = 0;
    s.acc[1]         = 0;
    s.sampleCnt      = 0;
    s.hfiTheta_Q15   = Fd::RadToQ15(hfi_theta);
    s.hfiOmegaRpt    = rpt;
    s.hfi_Q15        = hfi;
    s.dDc_Q15        = dc;
    s.hfiAxisD       = axisD;
    s.waitStart      = pTicks;
  };
  auto computeInd = [this, &s, cNorm, omega]() -> float {
    float Is  = 2.0 * s.acc[0] * cNorm;
    float Ic  = 2.0 * s.acc[1] * cNorm;
    float V   = vs2f(s.hfi_Q15);
    float I2  = Is * Is + Ic * Ic;
    float Z2  = V * V / I2;
    float Rs2 = s.result.res_ohm * s.result.res_ohm;
    return sqrtf(Z2 - Rs2) / omega;
  };
  switch (s.pc) {
  case 0: inject(dc, hfi, Fd::HalfPi, 0, true); s.pc++;
  case 1:
    if (pTicks - s.waitStart < c.minSettleTicks) return;
    s.sampleCnt = samples;
    s.pc++;
  case 2:
    if (s.sampleCnt != 0) return;
    {
      const int16_t vHfi_Q15    = ((int32_t)s.hfi_Q15 * s.sin_Q15) >> 15;
      float         V           = vs2f(s.dDc_Q15 + vHfi_Q15);
      float         I           = (double)s.acc[0] * cNorm;
      scommState.result.res_ohm = V / I;
    }
    inject(dc, hfi, 0, rpt, true);
    s.pc++;
  case 3:
    if (pTicks - s.waitStart < c.minSettleTicks) return;
    s.sampleCnt = samples;
    s.pc++;
  case 4:
    if (s.sampleCnt != 0) return;
    s.result.indD_h = computeInd();
    inject(dc, hfi, 0, rpt, false);
    s.pc++;
  case 5:
    if (pTicks - s.waitStart < c.minSettleTicks) return;
    s.sampleCnt = samples;
    s.pc++;
  case 6:
    if (s.sampleCnt != 0) return;
    s.result.indQ_h = computeInd();
  }
  // Deinitialize
  RemTask(&PmsmControl::ScommTask);
}

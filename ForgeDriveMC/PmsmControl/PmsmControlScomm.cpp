#include "Atomic.h"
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
  if (!PushTask(&PmsmControl::ScommTask)) {
    state.fault    |= PmsmFault_TaskStack;
    control.mcMode  = McMode_Idle;
    return;
  }
  state.eTheta_Q15 = 0;
  scommState.pc    = 0;
  scommState.sampleCnt.store(0);
  control.elecMode = ElecMode_Voltage;
}
void PmsmControl::ScommInit() {}
void PmsmControl::ScommOnExit() {}
void PmsmControl::ScommXmcLoop() {}
void PmsmControl::ScommPwmLoop() {
  int16_t        sin, cos;
  const uint32_t remaining = scommState.sampleCnt.load(std::memory_order_acquire);
  Fd::SinCos_Q15(scommState.hfiTheta_Q15, sin, cos);
  int16_t vHfi_Q15 = ((int32_t)scommState.hfi_Q15 * sin) >> 15;
  focState.dSp_Q15 = scommState.dDc_Q15 + (scommState.hfiAxisD ? vHfi_Q15 : 0);
  focState.qSp_Q15 = (scommState.hfiAxisD ? 0 : vHfi_Q15);
  FocPwmLoop();
  if (remaining) { // Heterodyning
    int16_t curr       = scommState.hfiAxisD ? focState.cD_Q15 : focState.cQ_Q15;
    scommState.acc[0] += (int32_t)curr * scommState.sin_Q15;
    scommState.acc[1] += (int32_t)curr * scommState.cos_Q15;
    scommState.sampleCnt.store(remaining - 1, std::memory_order_release);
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
  const float    omega   = 2.0f * Fd::Pi * Mc3p::Handle().config.pwm_hz * Fd::Q15ToF(rpt);
  const float    cNorm   = (double)FDMC3P_CS_SCALE / ((double)samples * (1UL << 30));
  const uint32_t pTick   = pTicks.load(std::memory_order_relaxed);
  auto           inject  = [this, pTick, &s](int16_t dc, int16_t hfi, float hfi_theta, int16_t rpt, bool axisD) {
    const int16_t   theta_Q15 = Fd::RadToQ15(hfi_theta);
    Fd::AtomicGuard guard;
    s.sampleCnt.store(0, std::memory_order_relaxed);
    state.eTheta_Q15 = 0;
    s.acc[0]         = 0;
    s.acc[1]         = 0;
    s.hfiTheta_Q15   = theta_Q15;
    s.hfiOmegaRpt    = rpt;
    s.hfi_Q15        = hfi;
    s.dDc_Q15        = dc;
    s.hfiAxisD       = axisD;
    s.waitStart      = pTick;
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
    if (pTick - s.waitStart < c.minSettleTicks) return;
    s.sampleCnt.store(samples, std::memory_order_release);
    s.pc++;
  case 2:
    if (s.sampleCnt.load(std::memory_order_acquire) != 0) return;
    {
      const float V    = vs2f(dc + hfi);
      const float I    = (double)s.acc[0] * cNorm;
      s.result.res_ohm = V / I;
    }
    inject(dc, hfi, 0, rpt, true);
    s.pc++;
  case 3:
    if (pTick - s.waitStart < c.minSettleTicks) return;
    s.sampleCnt.store(samples, std::memory_order_release);
    s.pc++;
  case 4:
    if (s.sampleCnt.load(std::memory_order_acquire) != 0) return;
    s.result.indD_h = computeInd();
    inject(dc, hfi, 0, rpt, false);
    s.pc++;
  case 5:
    if (pTick - s.waitStart < c.minSettleTicks) return;
    s.sampleCnt.store(samples, std::memory_order_release);
    s.pc++;
  case 6:
    if (s.sampleCnt.load(std::memory_order_acquire) != 0) return;
    s.result.indQ_h = computeInd();
  }
  // Deinitialize
  RemTask(&PmsmControl::ScommTask);
}

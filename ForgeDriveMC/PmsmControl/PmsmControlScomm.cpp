#include "Mc3p.h"
#include "PmsmControl.h"
#include "dsp/fast_math_functions.h"
#include "trig.h"
#include <cstdint>
// Builds upon FOC to run, tune and identify parameters
void PmsmControl::ScommInit() {}
void PmsmControl::ScommOnEnter(McMode prev_mct) {
  FocOnEnter(prev_mct);
  scommState.idStage     = IdStage_Res;
  control.elecMode       = ElecMode_Voltage;
  scommState.hfiOmegaRpt = Fd::FToQ15(1.0f / scommCfg.hfiN);
  scommState.dcVinj_Q15  = Fd::FToQ15(scommCfg.dcVinj / FDMC3P_VS_SCALE);
  scommState.hfiVinj_Q15 = Fd::FToQ15(scommCfg.hfiVinj / FDMC3P_VS_SCALE);
}
void PmsmControl::ScommOnExit() {}
void PmsmControl::ScommPwmLoop() {
  int16_t sin, cos;
  // Hfi added logic here......
  switch (scommState.idStage) {
  case IdStage_Res: {
    if (scommState.sampleCnt && scommState.idSub == IdSubStage_ActiveSampling) {
      scommState.acc[0]    += focState.cD_Q15;
      scommState.sampleCnt  = scommState.sampleCnt - 1;
    }
    break;
  }
  case IdStage_IndD: {
    Fd::SinCos_Q15(scommState.hfiTheta_Q15, sin, cos);
    focState.dSp_Q15 = ((int64_t)scommState.hfiVinj_Q15 * sin) >> 15;
    focState.qSp_Q15 = 0;
    if (scommState.sampleCnt && scommState.idSub == IdSubStage_ActiveSampling) {
      // Heterodyne the read current.....
      int16_t hfiD          = ((int32_t)focState.cD_Q15 * sin) >> 15;
      int16_t hfiQ          = ((int32_t)focState.cD_Q15 * cos) >> 15;
      scommState.acc[0]    += hfiD;
      scommState.acc[1]    += hfiQ;
      scommState.sampleCnt  = scommState.sampleCnt - 1;
    }
    scommState.hfiTheta_Q15 += scommState.hfiOmegaRpt;
    break;
  }
  case IdStage_IndQ: {
    Fd::SinCos_Q15(scommState.hfiTheta_Q15, sin, cos);
    focState.dSp_Q15 = 0;
    focState.qSp_Q15 = ((int64_t)scommState.hfiVinj_Q15 * sin) >> 15;
    if (scommState.sampleCnt && scommState.idSub == IdSubStage_ActiveSampling) {
      // Heterodyne the read current.....
      int16_t hfiD          = ((int32_t)focState.cQ_Q15 * sin) >> 15;
      int16_t hfiQ          = ((int32_t)focState.cQ_Q15 * cos) >> 15;
      scommState.acc[0]    += hfiD;
      scommState.acc[1]    += hfiQ;
      scommState.sampleCnt  = scommState.sampleCnt - 1;
    }
    scommState.hfiTheta_Q15 += scommState.hfiOmegaRpt;
    break;
  }
  default: break;
  }
  FocPwmLoop();
}
void PmsmControl::ScommXmcLoop() {
  // Go step by step into identification process...
  // First Identify DC resistance
  switch (scommState.idStage) {
  case IdStage_Res: {
    // Apply constant dc voltage on d-axis
    // Force angle and speed to 0
    state.eTheta_Q15 = 0;
    focState.dSp_Q15 = scommState.dcVinj_Q15;
    focState.qSp_Q15 = 0;
    // wait for electrical settling
    switch (scommState.idSub) {
    case IdSubStage_SettleStart:
      scommState.eSettleStartTick = pTicks;
      scommState.idSub            = IdSubStage_SettleWait;
      scommState.acc[0]           = 0;
      scommState.sampleCnt        = 1 << scommCfg.oversampleBits;
      break;
    case IdSubStage_SettleWait:
      if (pTicks - scommState.eSettleStartTick > scommCfg.minSettleTicks) { scommState.idSub = IdSubStage_ActiveSampling; }
      break;
    case IdSubStage_ActiveSampling:
      if (scommState.sampleCnt == 0) {
        scommState.model.res_ohm = vs2f(scommState.dcVinj_Q15) / cs2f((scommState.acc[0] >> scommCfg.oversampleBits));
        scommState.idStage       = IdStage_IndD;
        scommState.idSub         = IdSubStage_SettleStart;
      }
      break;
    default: break;
    }
    break;
  }
  case IdStage_IndD: {
    state.eTheta_Q15 = 0;
    // wait for electrical settling
    switch (scommState.idSub) {
    case IdSubStage_SettleStart:
      scommState.eSettleStartTick = pTicks;
      scommState.idSub            = IdSubStage_SettleWait;
      scommState.acc[0]           = 0;
      scommState.acc[1]           = 0;
      scommState.sampleCnt        = 1 << scommCfg.oversampleBits;
      break;
    case IdSubStage_SettleWait:
      if (pTicks - scommState.eSettleStartTick > scommCfg.minSettleTicks) { scommState.idSub = IdSubStage_ActiveSampling; }
      break;
    case IdSubStage_ActiveSampling:
      if (scommState.sampleCnt == 0) {
        int16_t Idd   = scommState.acc[0] >> scommCfg.oversampleBits;
        int16_t Idq   = scommState.acc[1] >> scommCfg.oversampleBits;
        int16_t Imag2 = (((int32_t)Idd * Idd) + ((int32_t)Idq * Idq)) >> 15;
        int16_t Imag;
        arm_sqrt_q15(Imag2, &Imag);
        float Zd                = vs2f(scommState.hfiVinj_Q15) / (cs2f(2 * Imag));
        float Xd                = sqrt(Zd * Zd - scommState.model.res_ohm * scommState.model.res_ohm);
        scommState.model.indD_h = (Xd) / (Fd::Q15ToRad(scommState.hfiOmegaRpt) * MC3P1.config.pwm_hz);
        scommState.idSub        = IdSubStage_SettleStart;
        scommState.idStage      = IdStage_Rest0;
      }
      break;
    default: break;
    }
  }
  case IdStage_Rest0: {
    switch (scommState.idSub) {
    case IdSubStage_SettleStart:
      scommState.eSettleStartTick = pTicks;
      scommState.idSub            = IdSubStage_SettleWait;
      scommState.acc[0]           = 0;
      scommState.acc[1]           = 0;
      scommState.sampleCnt        = 1 << scommCfg.oversampleBits;
      state.eTheta_Q15            = 0;
      focState.dSp_Q15            = 0;
      focState.qSp_Q15            = 0;
      break;
    case IdSubStage_SettleWait:
      if (pTicks - scommState.eSettleStartTick > scommCfg.minSettleTicks) {
        scommState.idSub   = IdSubStage_SettleStart;
        scommState.idStage = IdStage_IndQ;
      }
      break;
    default: break;
    }
  }
  case IdStage_IndQ: {
    state.eTheta_Q15 = 0;
    // wait for electrical settling
    switch (scommState.idSub) {
    case IdSubStage_SettleStart:
      scommState.eSettleStartTick = pTicks;
      scommState.idSub            = IdSubStage_SettleWait;
      scommState.acc[0]           = 0;
      scommState.acc[1]           = 0;
      scommState.sampleCnt        = 1 << scommCfg.oversampleBits;
      break;
    case IdSubStage_SettleWait:
      if (pTicks - scommState.eSettleStartTick > scommCfg.minSettleTicks) {
        scommState.eSettleStartTick = pTicks;
        scommState.idSub            = IdSubStage_ActiveSampling;
      }
      break;
    case IdSubStage_ActiveSampling:
      if (scommState.sampleCnt == 0) {
        int16_t Iqd   = scommState.acc[0] >> (scommCfg.oversampleBits);
        int16_t Iqq   = scommState.acc[1] >> (scommCfg.oversampleBits);
        int16_t Imag2 = (((int32_t)Iqd * Iqd) + ((int32_t)Iqq * Iqq)) >> 15;
        int16_t Imag;
        arm_sqrt_q15(Imag2, &Imag);
        float Zq                = vs2f(scommState.hfiVinj_Q15) / (cs2f(2 * Imag));
        float Xq                = sqrt(Zq * Zq - scommState.model.res_ohm * scommState.model.res_ohm);
        scommState.model.indQ_h = (Xq) / (Fd::Q15ToRad(scommState.hfiOmegaRpt) * MC3P1.config.pwm_hz);
        scommState.idSub        = IdSubStage_SettleStart;
        scommState.idStage      = IdStage_Res;
      }
      break;
    default: break;
    }
  }
  default: break;
  }
}

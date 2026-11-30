#include "PmsmControl.h"
#include "dsp/controller_functions.h"
#include "dsp/fast_math_functions.h"
#include <cstdint>
// Builds upon FOC to run, tune and identify parameters
void PmsmControl::ScommInit() {}
void PmsmControl::ScommOnEnter(McMode prev_mct) {
  scommState.idStage     = IdStage_Res;
  control.elecMode       = ElecMode_Voltage;
  scommState.hfiOmegaRpt = static_cast<int32_t>((scommState.HFI_ANGLE_SCALE / scommCfg.hfiN) * INT32_MAX);
  scommState.dcVinj_Q31  = FDMC3P_F2VS(scommCfg.dcVinj);
  scommState.hfiVinj_Q31 = FDMC3P_F2VS(scommCfg.hfiVinj);
}
void PmsmControl::ScommOnExit() {}
void PmsmControl::ScommPwmLoop() {
  int32_t sin, cos;
  // Hfi added logic here......
  switch (scommState.idStage) {
  case IdStage_Res: {
    if (scommState.sampleCnt && scommState.idSub == IdSubStage_ActiveSampling) {
      scommState.accumulate0 += focState.cD_Q31;
      scommState.sampleCnt    = scommState.sampleCnt - 1;
    }
    break;
  }
  case IdStage_IndD: {
    arm_sin_cos_q31(scommState.hfiTheta_Q31, &sin, &cos);
    focState.dSp_Q31 = ((int64_t)scommState.hfiVinj_Q31 * sin) >> 31;
    focState.qSp_Q31 = 0;
    if (scommState.sampleCnt && scommState.idSub == IdSubStage_ActiveSampling) {
      // Heterodyne the read current.....
      int32_t hfiD            = ((int64_t)focState.cD_Q31 * sin) >> 31;
      int32_t hfiQ            = ((int64_t)focState.cD_Q31 * cos) >> 31;
      scommState.accumulate0 += hfiD;
      scommState.accumulate1 += hfiQ;
      scommState.sampleCnt    = scommState.sampleCnt - 1;
    }
    scommState.hfiTheta_Q31 += scommState.hfiOmegaRpt;
    break;
  }
  case IdStage_IndQ: {
    arm_sin_cos_q31(scommState.hfiTheta_Q31, &sin, &cos);
    focState.dSp_Q31 = 0;
    focState.qSp_Q31 = ((int64_t)scommState.hfiVinj_Q31 * sin) >> 31;
    if (scommState.sampleCnt && scommState.idSub == IdSubStage_ActiveSampling) {
      // Heterodyne the read current.....
      int32_t hfiD            = ((int64_t)focState.cQ_Q31 * sin) >> 31;
      int32_t hfiQ            = ((int64_t)focState.cQ_Q31 * cos) >> 31;
      scommState.accumulate0 += hfiD;
      scommState.accumulate1 += hfiQ;
      scommState.sampleCnt    = scommState.sampleCnt - 1;
    }
    scommState.hfiTheta_Q31 += scommState.hfiOmegaRpt;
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
    state.eTheta_Q31 = 0;
    focState.dSp_Q31 = scommState.dcVinj_Q31;
    focState.qSp_Q31 = 0;
    // wait for electrical settling
    switch (scommState.idSub) {
    case IdSubStage_SettleStart:
      scommState.eSettleStartTick = pTicks;
      scommState.idSub            = IdSubStage_SettleWait;
      scommState.accumulate0      = 0;
      scommState.sampleCnt        = 1 << scommCfg.oversampleBits;
      break;
    case IdSubStage_SettleWait:
      if (pTicks - scommState.eSettleStartTick > scommCfg.minSettleTicks) { scommState.idSub = IdSubStage_ActiveSampling; }
      break;
    case IdSubStage_ActiveSampling:
      if (scommState.sampleCnt == 0) {
        scommState.model.res_ohm = FDMC3P_VS2F(scommState.dcVinj_Q31) / FDMC3P_CS2F((scommState.accumulate0 >> scommCfg.oversampleBits));
        scommState.idStage       = IdStage_IndD;
        scommState.idSub         = IdSubStage_SettleStart;
      }
      break;
    default: break;
    }
    break;
  }
  case IdStage_IndD: {
    state.eTheta_Q31 = 0;
    // wait for electrical settling
    switch (scommState.idSub) {
    case IdSubStage_SettleStart:
      scommState.eSettleStartTick = pTicks;
      scommState.idSub            = IdSubStage_SettleWait;
      scommState.accumulate0      = 0;
      scommState.accumulate1      = 0;
      scommState.sampleCnt        = 1 << scommCfg.oversampleBits;
      break;
    case IdSubStage_SettleWait:
      if (pTicks - scommState.eSettleStartTick > scommCfg.minSettleTicks) { scommState.idSub = IdSubStage_ActiveSampling; }
      break;
    case IdSubStage_ActiveSampling:
      if (scommState.sampleCnt == 0) {
        int32_t Idd   = scommState.accumulate0 >> scommCfg.oversampleBits;
        int32_t Idq   = scommState.accumulate1 >> scommCfg.oversampleBits;
        int32_t Imag2 = (((int64_t)Idd * Idd) + ((int64_t)Idq * Idq)) >> 31;
        int32_t Imag;
        arm_sqrt_q31(Imag2, &Imag);
        float Zd                = vs2f(scommState.hfiVinj_Q31) / (cs2f(2 * Imag));
        float Xd                = sqrt(Zd * Zd - scommState.model.res_ohm * scommState.model.res_ohm);
        scommState.model.indD_h = (Xd) / (theta2f(scommState.hfiOmegaRpt) * pwm_hz);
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
      scommState.accumulate0      = 0;
      scommState.accumulate1      = 0;
      scommState.sampleCnt        = 1 << scommCfg.oversampleBits;
      state.eTheta_Q31            = 0;
      focState.dSp_Q31            = 0;
      focState.qSp_Q31            = 0;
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
    state.eTheta_Q31 = 0;
    // wait for electrical settling
    switch (scommState.idSub) {
    case IdSubStage_SettleStart:
      scommState.eSettleStartTick = pTicks;
      scommState.idSub            = IdSubStage_SettleWait;
      scommState.accumulate0      = 0;
      scommState.accumulate1      = 0;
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
        int32_t Iqd   = scommState.accumulate0 >> (scommCfg.oversampleBits);
        int32_t Iqq   = scommState.accumulate1 >> (scommCfg.oversampleBits);
        int32_t Imag2 = (((int64_t)Iqd * Iqd) + ((int64_t)Iqq * Iqq)) >> 31;
        int32_t Imag;
        arm_sqrt_q31(Imag2, &Imag);
        float Zq                = vs2f(scommState.hfiVinj_Q31) / (cs2f(2 * Imag));
        float Xq                = sqrt(Zq * Zq - scommState.model.res_ohm * scommState.model.res_ohm);
        scommState.model.indQ_h = (Xq) / (theta2f(scommState.hfiOmegaRpt) * pwm_hz);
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

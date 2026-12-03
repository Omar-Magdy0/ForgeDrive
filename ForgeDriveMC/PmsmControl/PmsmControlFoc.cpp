#include "PmsmControl.h"
#include "PosDriver/PosDriver.h"
#include "control.h"
#include "fdmc.pb.h"
#include "math/qmath.h"
#include "trig.h"
#include <cmath>
#include <cstdint>
constexpr int32_t PosErrStep = 2147483648.0 / 3600;
void              PmsmControl::FocInit() {}
void              PmsmControl::FocOnEnter(McMode prev_mct) {
  focState.pidCD.Reset();
  focState.pidCQ.Reset();
  control.pidPosition.Reset();
  control.pidSpeed.Reset();
  control.posLoopCnt = 0;
  control.elecMode   = ElecMode_Current;
  ModelUpdate();
}
void PmsmControl::FocOnExit() {}
void PmsmControl::FocXmcLoop() {
  POS1.XTickEnter(pTicks);
  POS1.GetThetaOmega(state.theta_Q31, state.omega_Q15, model.polePairs);
  if (control.posLoopCnt == 0) {
    if (control.mechMode == MechMode_Position) {
      int32_t eTheta_Q31 = Fd::Clamp(state.thetaSp_Q31 - state.theta_Q31, -PosErrStep, PosErrStep);
      state.omegaSp_Q15  = Fd::Sat_Q31(state.omegaSp_Q15 + control.pidPosition.Step(eTheta_Q31));
    } else {
      control.pidPosition.Step(0);
    }
    control.posLoopCnt = conf.posRate;
  }
  control.posLoopCnt--;
  if (control.mechMode == MechMode_Position || control.mechMode == MechMode_Speed) {
    int32_t eOmega_Q15  = ((int64_t)state.omegaSp_Q15 - state.omega_Q15) >> 2;
    state.eTorqueSp_Q15 = Fd::Sat_Q15((int32_t)state.eTorqueSp_Q15 + (control.pidSpeed.Step(eOmega_Q15) >> 16));
  } else {
    control.pidSpeed.Step(0);
  }
  // TODO: Ultra optimized fixed point MPTA , precompute cooffetients, max-alpha-min-beta square root, turning it into semi linear
  // Normal Mode, Iq = T/Kt = Iq = G*T
  if (!focState.mptaActive) {
    focState.qSp_Q15 = (state.eTorqueSp_Q15);
    focState.dSp_Q15 = 0;
  } else {
  }
  uint16_t cMagSp_UQ15 = Fd::MaxaMinb_UQ15(focState.qSp_Q15, focState.dSp_Q15);
  if (cMagSp_UQ15 > control.maxCMag_UQ15) {
    focState.dSp_Q15 = ((int32_t)focState.dSp_Q15 * (int32_t)control.maxCMag_UQ15) / cMagSp_UQ15;
    focState.qSp_Q15 = ((int32_t)focState.qSp_Q15 * (int32_t)control.maxCMag_UQ15) / cMagSp_UQ15;
  }
  control.maxVMag_UQ15 = (uint64_t(state.vBus_Q15) * (int32_t)((int32_t)(MC3P1.maxDuty - MC3P1.minDuty) * (int32_t)focState.maxModIdxInvSqrt3_UQ15)) >> 30;
  POS1.XTickExit();
}
void PmsmControl::FocPwmLoop() {
  state.vBus_Q15 = eSyncMeas.svm.vBus_Q15;
  POS1.PTickEnter(pTicks);
  POS1.GetETheta(state.eTheta_Q15, model.polePairs);
  int16_t sin, cos;
  int16_t cAlpha_Q15, cBeta_Q15;
  int16_t valpha_Q15, vBeta_Q15;
  Fd::SinCos_Q15(state.eTheta_Q15, sin, cos);
  Fd::Clarke_Q15(eSyncMeas.svm.cU_Q15, eSyncMeas.svm.cV_Q15, cAlpha_Q15, cBeta_Q15);
  Fd::Park_Q15(cAlpha_Q15, cBeta_Q15, sin, cos, focState.cD_Q15, focState.cQ_Q15);
  int32_t power_Q30 = Fd::MulAdd_Q15(focState.cD_Q15, focState.vD_Q15, focState.cQ_Q15, focState.vQ_Q15);
  state.power_Q30   = power_Q30 + (power_Q30 >> 1);
  state.cMag_UQ15   = Fd::MaxaMinb_UQ15(focState.cQ_Q15, focState.cD_Q15);
  if ((int32_t)state.vBus_Q15 > (int32_t)control.maxVBus_UQ15) state.fault |= (uint32_t)PmsmFault_Ovlo;
  else if ((int32_t)state.vBus_Q15 < (int32_t)control.minVBus_UQ15) state.fault |= (uint32_t)PmsmFault_Uvlo;
  else {
    state.cBus_Q15 = state.power_Q30 / state.vBus_Q15;
    if (state.cBus_Q15 > (int32_t)control.tripCBus_UQ15 || state.cBus_Q15 < -(int32_t)control.tripCBus_UQ15) state.fault |= (uint32_t)PmsmFault_Overcurrent;
  }
  if (state.cMag_UQ15 > control.tripCMag_UQ15) state.fault |= (uint32_t)PmsmFault_Overcurrent;
  if (state.fault != (uint32_t)PmsmFault_Ok) {
    FdMc3p_WriteFloat(MC3P1);
    POS1.PTickExit();
    return;
  }
  if (control.elecMode == ElecMode_Current) {
    int16_t ed      = Fd::SatSub_Q15(focState.dSp_Q15, focState.cD_Q15);
    int16_t eq      = Fd::SatSub_Q15(focState.qSp_Q15, focState.cQ_Q15);
    focState.vD_Q15 = Fd::Sat_Q15(focState.vD_Q15 + focState.pidCD.Step(ed));
    focState.vQ_Q15 = Fd::Sat_Q15(focState.vQ_Q15 + focState.pidCQ.Step(eq));
  } else {
    focState.pidCD.Step(0);
    focState.pidCQ.Step(0);
    focState.vD_Q15 = focState.dSp_Q15;
    focState.vQ_Q15 = focState.qSp_Q15;
  }
  // Circular overmodulation clamping
  uint16_t magV_UQ15 = Fd::MaxaMinb_UQ15(focState.vD_Q15, focState.vQ_Q15);
  if (magV_UQ15 > control.maxVMag_UQ15) {
    uint16_t scale_UQ15 = ((uint32_t)control.maxVMag_UQ15 << 15) / magV_UQ15;
    focState.vD_Q15     = ((int32_t)focState.vD_Q15 * (int32_t)scale_UQ15) >> 15;
    focState.vQ_Q15     = ((int32_t)focState.vQ_Q15 * (int32_t)scale_UQ15) >> 15;
  }
  int16_t alpha_Q15, beta_Q15;
  Fd::InvPark_Q15(focState.vD_Q15, focState.vQ_Q15, sin, cos, valpha_Q15, vBeta_Q15);
  alpha_Q15 = ((int32_t)valpha_Q15 << 15) / (state.vBus_Q15);
  beta_Q15  = ((int32_t)vBeta_Q15 << 15) / (state.vBus_Q15);
  FdMc3p_WriteSvm(MC3P1, alpha_Q15, beta_Q15);
  POS1.PTickExit();
}
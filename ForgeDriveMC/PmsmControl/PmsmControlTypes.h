#pragma once
#include "math/qmath.h"
#include <cstdint>
extern "C" {
#include "fdmc/fdmc.pb.h"
}
struct CoreState {
  uint32_t fault;
  uint16_t vBus_Q15; /** DC bus voltage (V). */
  int32_t  cBus_Q15;
  uint16_t cMag_UQ15;
  int32_t  power_Q30;
  int16_t  eTheta_Q15;
  int64_t  theta_Q31;
  int64_t  thetaSp_Q31;
  int32_t  omega_Q15; /** Mechanical Angular velocity rad per second*/
  int32_t  omegaSp_Q15;
  int16_t  eTorqueSp_Q15;
};
struct CoreControl {
  float       invKt;
  uint16_t    maxCMag_UQ15;
  uint16_t    maxVMag_UQ15;
  uint16_t    maxVBus_UQ15;
  uint16_t    minVBus_UQ15;
  uint16_t    tripCMag_UQ15;
  uint32_t    tripCBus_UQ15;
  Fd::Pid_Q31 pidPosition;
  Fd::Pid_Q31 pidSpeed;
  uint8_t     posLoopCnt = 0;
  McMode      mcMode     = McMode_Idle; /** Current control mode. */
  MechMode    mechMode;                 /** Mechanical control type */
  ElecMode    elecMode;                 /** Current error type. */
};
struct FocState {
  Fd::Pid_Q15 pidCD                  = Fd::Pid_Q15(0, 0, 0);
  Fd::Pid_Q15 pidCQ                  = Fd::Pid_Q15(0, 0, 0);
  int16_t     vD_Q15                 = 0;
  int16_t     vQ_Q15                 = 0;
  int16_t     cD_Q15                 = 0;
  int16_t     cQ_Q15                 = 0;
  int16_t     dSp_Q15                = 0;
  int16_t     qSp_Q15                = 0;
  bool        mptaActive             = false;
  uint16_t    maxModIdxInvSqrt3_UQ15 = Fd::InvSqrt3_Q15;
};
struct ScommState {
  int16_t dcVinj_Q15;
  int16_t hfiVinj_Q15;
  // States
  int64_t    acc[2];       /// 0 for D-axis, 1 for Q-axis
  int16_t    cStack[3][2]; /// Current Record per stage filtered, 2x current 0 for D-axis, 1 for Q-axis
  uint32_t   sampleCnt;    /** Remaining samples for current step. */
  int16_t    hfiOmegaRpt;  // Rad per tick
  int16_t    hfiTheta_Q15; /** High-frequency injection angle */
  uint32_t   eSettleStartTick = 0;
  IdStage    idStage;
  IdSubStage idSub;
  // Results
  PmsmModel model;
};
#pragma once
#include "Atomic.h"
#include "math/qmath.h"
#include <cstdint>
extern "C" {
#include "fdmc/fdmc.pb.h"
}
struct CoreState {
  Fd::Atomic<uint32_t> fault;
  uint16_t             vBus_Q15; /** DC bus voltage (V). */
  int32_t              cBus_Q15;
  uint16_t             cMag_UQ15;
  int32_t              power_Q30;
  int16_t              eTheta_Q15;
  int64_t              theta_Q31;
  int64_t              thetaSp_Q31;
  int32_t              omega_Q15; /** Mechanical Angular velocity rad per second*/
  int32_t              omegaSp_Q15;
  int16_t              eTorqueSp_Q15;
};
struct CoreControl {
  float        invKt;
  uint16_t     maxCMag_UQ15;
  uint16_t     maxVBus_UQ15;
  uint16_t     minVBus_UQ15;
  uint16_t     tripCMag_UQ15;
  uint32_t     tripCBus_UQ15;
  Fd::Pid_Q31  pidPosition;
  Fd::Pid_Q31  pidSpeed;
  unsigned int posLoopCnt = 0;
  McMode       mcMode     = McMode_Idle; /** Current control mode. */
  MechMode     mechMode;                 /** Mechanical control type */
  ElecMode     elecMode;                 /** Current error type. */
};
struct FocState {
  Fd::Pid_Q15 pidCD      = Fd::Pid_Q15(0, 0, 0);
  Fd::Pid_Q15 pidCQ      = Fd::Pid_Q15(0, 0, 0);
  int16_t     vD_Q15     = 0;
  int16_t     vQ_Q15     = 0;
  int16_t     cD_Q15     = 0;
  int16_t     cQ_Q15     = 0;
  int16_t     dSp_Q15    = 0;
  int16_t     qSp_Q15    = 0;
  bool        mptaActive = false;
  int16_t     maxMod_Q15 = 0;
};
struct ScommState {
  // States
  int16_t              dDc_Q15;
  int16_t              sin_Q15;
  int16_t              cos_Q15;
  int16_t              hfi_Q15;
  bool                 hfiAxisD;
  int64_t              acc[2];       // 0 for D-axis, 1 for Q-axis
  Fd::Atomic<uint32_t> sampleCnt;    /** Remaining samples for current step. */
  int16_t              hfiOmegaRpt;  // Rad per tick
  int16_t              hfiTheta_Q15; /** High-frequency injection angle */
  uint32_t             waitStart = 0;
  PmsmModel            result;
  uint16_t             pc;
};
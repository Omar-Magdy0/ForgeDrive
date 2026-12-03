#include "PmsmControl.h"
#include "Mc3p.h"
#include "PosDriver/PosDriver.h"
#include "qmath.h"
#include "trig.h"
PmsmErr PmsmControl::Init() {
  pTicks = 0;
  xTicks = 0;
  ModelUpdate();
  ConfigGenUpdate();
  /* mode initialization*/
  vs2f(state.vBus_Q15);
  cs2f(state.cBus_Q15);
  Fd::Q15ToRad(state.eTheta_Q15);
  state.fault = PmsmFault_Ok;
  ScommInit();
  FocInit();
  /* hardware initialization */
  POS1.Init();
  FdMc3p_Init(MC3P1);
  FdMc3p_WriteFloat(MC3P1);
  return PmsmErr_Ok;
};
void PmsmControl::ConfigGenUpdate() {
  control.maxCMag_UQ15  = Fd::FToUQ15(Fd::Abs(conf.maxCMag / FDMC3P_CS_SCALE));
  control.tripCMag_UQ15 = Fd::FToUQ15(Fd::Abs(conf.tripCMag / FDMC3P_CS_SCALE));
  control.tripCBus_UQ15 = Fd::FToUQ15(Fd::Abs(conf.tripCBus / FDMC3P_CS_SCALE));
  control.minVBus_UQ15  = Fd::FToUQ15(Fd::Abs(conf.minVBus / FDMC3P_VS_SCALE));
  control.maxVBus_UQ15  = Fd::FToUQ15(Fd::Abs(conf.maxVBus / FDMC3P_VS_SCALE));
  xTicksPeriod_ns       = 1'000'000'000 / conf.xtick_hz;
}
void PmsmControl::ModelUpdate() {
  const float kt = model.flux_wb * model.polePairs;
  control.invKt  = (kt != 0.0f) ? (1.0f / kt) : 0.0f;
}
void PmsmControl::XmcLoop() {
  switch (control.mcMode) {
  case McMode_Foc: return FocXmcLoop();
  case McMode_Scomm: return ScommXmcLoop();
  default: break;
  }
  xTicks = xTicks + 1;
}
void PmsmControl::PwmConfigUpdate(ConfigPwm cfg) {
  auto& mc3p_inst          = MC3P1;
  pTickPeriod_ns           = static_cast<uint32_t>(1'000'000'000 / static_cast<float>(cfg.pwm_hz));
  MC3P1.config.pwm_hz      = cfg.pwm_hz;
  MC3P1.config.deadtime_ns = cfg.deadtime_ns;
  MC3P1.config.minDuty     = cfg.minDuty;
  MC3P1.config.maxDuty     = cfg.maxDuty;
  MC3P1.config.dtcThresh   = cfg.dtcThresh;
  MC3P1.config.dtcActive   = cfg.dtcActive;
  FdMc3p_ReconfigurePwm(MC3P1);
  focState.maxMod_Q15 = roundf(cfg.maxModIdx * Fd::InvSqrt3) * ((int32_t)MC3P1.maxDuty - MC3P1.minDuty - (MC3P1.config.dtcActive ? 2 * MC3P1.dtcComp_Q15 : 0));
}
void PmsmControl::PwmLoop() {
  uint32_t start = FdDrv_DwtTick();
  FdMc3p_ReadSync(MC3P1, &eSyncMeas);
  switch (control.mcMode) {
  case McMode_Idle: FdMc3p_WriteFloat(MC3P1); break;
  case McMode_Foc: return FocPwmLoop();
  case McMode_Scomm: return ScommPwmLoop();
  default: break;
  }
  pTicks                    = pTicks + 1;
  volatile uint32_t elapsed = FdDrv_DwtTick() - start;
}
void PmsmControl::SetControlMode(McMode mcMode) {
  if (control.mcMode != mcMode) {
    // Exit current mode
    switch (control.mcMode) {
    case McMode_Foc: FocOnExit(); break;
    case McMode_Scomm: ScommOnExit(); break;
    default: break;
    }
    // Enter new mode
    switch (mcMode) {
    case McMode_Foc: FocOnEnter(control.mcMode); break;
    case McMode_Scomm: ScommOnEnter(control.mcMode); break;
    default: break;
    }
    control.mcMode = mcMode;
  }
}

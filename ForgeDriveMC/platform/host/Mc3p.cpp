#include "Mc3p.h"
#include "SilTick.h"
#include "platform.h"
#include "sil.h"
#include "SilScope.h"
#include "PosDriver/PosDriverSIL.h"
#include "PmsmControl/Sys.h"
#if defined(FDMC_POSITION_Hall) || defined(FDMC_POSITION_Encoder)
static SilPosition sensor;
#endif
#define SIL_DEFAULT_VCC 36.0f
FdMc3pPhaseState MC3P1_phase_state[3];
FdMc3pHandle     MC3P1;
static bool      mc3pFaulted;
void             postScanMethod() {
#if defined(FDMC_POSITION_Model)
  Sys::position.Update(sil);
#elif !defined(FDMC_POSITION_OpenLoop)
  sensor.Update(Sys::position, sil);
#endif
  FdMc3p_MC3P1_OnSyncScan();
  sil_input.load_torque = (dummy_load.K * sil.state.omega + dummy_load.B) * sil.state.omega + dummy_load.Tc;
  sil.step(sil_input);
  silScope.Capture(sil, sil_input.dt);
  SilTick::Instance().RegisterEvent((uint64_t)(1e9 / MC3P1.config.pwm_hz), postScanMethod);
}
static void dPsim_dTheta_Sine(double theta_e, double dPsi_dTheta[3]) {
  double amplitude = sil.param.motor_fluxLinkage; // Back EMF amplitude
  dPsi_dTheta[0]   = -amplitude * sin(theta_e);
  dPsi_dTheta[1]   = -amplitude * sin(theta_e - 2 * M_PI / 3);
  dPsi_dTheta[2]   = -amplitude * sin(theta_e + 2 * M_PI / 3);
};
static void dPsim_dTheta_Trapezoidal(double theta_e, double dPsi_dTheta[3]) {
  double amplitude = sil.param.motor_fluxLinkage; // Back EMF amplitude
  dPsi_dTheta[0]   = -amplitude * Sil::trapezoidal_wave(theta_e);
  dPsi_dTheta[1]   = -amplitude * Sil::trapezoidal_wave(theta_e - 2 * M_PI / 3);
  dPsi_dTheta[2]   = -amplitude * Sil::trapezoidal_wave(theta_e + 2 * M_PI / 3);
}
void PrvMc3p_MC3P1_HwInit(FdMc3pHandle* h) {
  mc3pFaulted = false;
  sil_input.dt                = 1.0f / h->config.pwm_hz;
  sil_input.load_torque       = 0.00;
  sil_input.vcc               = SIL_DEFAULT_VCC;
  sil.param.dPsim_dTheta      = dPsim_dTheta_Sine;
  sil.param.inv_Ron           = 0.008;
  sil.param.inv_Roff          = 1e6;
  sil.param.motor_pp          = Sys::pmsm1.model.polePairs;
  sil.param.motor_Rs          = 0.25;
  sil.param.motor_Ls          = 0.0008;
  sil.param.motor_Lm          = 0.0002;
  sil.param.motor_Ms          = sil.param.motor_Ls / 3;
  sil.param.motor_rotorOffset = 0;
  sil.param.motor_fluxLinkage = 0.025;
  sil.param.motor_B           = 1e-2;
  sil.param.motor_J           = 8e-5;
  sil.param.inv_deatime_ns    = h->config.deadtime_ns;
  sil.param.inv_pwm_freq      = h->config.pwm_hz;
  dummy_load.K                = 1.2e-5;
  dummy_load.J                = 1e-3;
  dummy_load.B                = 5e-2;
  dummy_load.Tc               = 0;
  sil.param.load_J            = dummy_load.J;
  h->maxDuty                  = (uint16_t)((h->config.maxDuty) * 0x7FFF);
  h->minDuty                  = (uint16_t)((h->config.minDuty) * 0x7FFF);
#if defined(FDMC_POSITION_Model)
  Sys::position.Update(sil);
#elif !defined(FDMC_POSITION_OpenLoop)
  sensor.Seed(Sys::position, sil);
#endif
  // compute deadtme compensation
  SilTick::Instance().RegisterEvent((uint64_t)(1e9 / h->config.pwm_hz), postScanMethod);
}
void PrvMc3p_MC3P1_SectorUpdate(FdMc3pHandle* h, FdMc3pSector sector) {
  FdMc3pMode cm = FdMc3p_Sector2Mode(sector);
  if (cm != h->mode) // mode changed... call mode update functions
  {
    switch (cm) {
    case FdMc3pMode_Trap: FdMc3p_MC3P1_WritePhaseState(h, FdMc3pPhaseState_Comp, FdMc3pPhaseState_Comp, FdMc3pPhaseState_Comp); break;
    case FdMc3pMode_Svm: FdMc3p_MC3P1_WritePhaseState(h, FdMc3pPhaseState_Comp, FdMc3pPhaseState_Comp, FdMc3pPhaseState_Comp); break;
    default: break;
    }
    h->mode = cm;
  }
  // update sector
  switch (h->mode) {
  case FdMc3pMode_Trap: break;
  case FdMc3pMode_Svm: break;
  default: break;
  }
  h->sectorLast = sector;
}
void PrvMc3p_MC3P1_OffsetCalib(FdMc3pHandle* h) {}
void FdMc3p_MC3P1_ReconfigurePwm(FdMc3pHandle* h) {
  h->maxDuty = (uint16_t)((h->config.maxDuty) * 0x7FFF);
  h->minDuty = (uint16_t)((h->config.minDuty) * 0x7FFF);
  PrvMc3p_DtcUpdateComp(h);
  sil_input.dt             = 1.0f / h->config.pwm_hz;
  sil.param.inv_pwm_freq   = h->config.pwm_hz;
  sil.param.inv_deatime_ns = h->config.deadtime_ns;
}
void FdMc3p_MC3P1_BgStartConv(FdMc3pHandle* h) {}
void FdMc3p_MC3P1_ReadSync(FdMc3pHandle* h, void* data) {
  uint8_t is_svm  = IS_SVM_SECTOR(h->sectorLast);
  uint8_t is_trap = IS_TRAP_SECTOR(h->sectorLast);
  if (is_svm) {
    // Convert float currents to Q15 format for the control algorithm
    // Scaling: 1.0A = X counts (adjust FD_MC3P_CS_SCALE to tune sensitivity)
    ((FdMc3pSvmData*)(data))->vBus_Q15 = FDMC3P_F2VS(sil_input.vcc);
    ((FdMc3pSvmData*)(data))->cU_Q15   = FDMC3P_F2CS(sil.state.ip[0]);
    ((FdMc3pSvmData*)(data))->cV_Q15   = FDMC3P_F2CS(sil.state.ip[1]);
    ((FdMc3pSvmData*)(data))->cW_Q15   = FDMC3P_F2CS(sil.state.ip[2]);
    PrvMc3p_DtcUpdatePolarity(h, ((FdMc3pSvmData*)(data))->cU_Q15, 0);
    PrvMc3p_DtcUpdatePolarity(h, ((FdMc3pSvmData*)(data))->cV_Q15, 1);
    PrvMc3p_DtcUpdatePolarity(h, ((FdMc3pSvmData*)(data))->cW_Q15, 2);
  } else if (is_trap) {
    // Back-EMF would be: Ke * ωe where ωe = pp * ω_mech
    ((FdMc3pSvmData*)(data))->vBus_Q15 = FDMC3P_F2VS(sil_input.vcc);
    float adc_syncRank1, adc_syncRank2;
    switch (h->sectorLast) {
    case FdMc3pSector_Trap1:
      adc_syncRank1 = sil.state.vp[2] - sil.state.vn;
      adc_syncRank2 = sil.state.ip[0];
      break;
    case FdMc3pSector_Trap2:
      adc_syncRank1 = sil.state.vp[1];
      adc_syncRank2 = sil.state.ip[0];
      break;
    case FdMc3pSector_Trap3:
      adc_syncRank1 = sil.state.vp[0];
      adc_syncRank2 = sil.state.ip[1];
      break;
    case FdMc3pSector_Trap4:
      adc_syncRank1 = sil.state.vp[2];
      adc_syncRank2 = sil.state.ip[1];
      break;
    case FdMc3pSector_Trap5:
      adc_syncRank1 = sil.state.vp[1];
      adc_syncRank2 = sil.state.ip[2];
      break;
    case FdMc3pSector_Trap6:
      adc_syncRank1 = sil.state.vp[0];
      adc_syncRank2 = sil.state.ip[2];
      break;
    default: break;
    }
    ((FdMc3pTrapData*)(data))->vBemf_Q15 = FDMC3P_F2VS(adc_syncRank1);
    ((FdMc3pTrapData*)(data))->cBus_Q15  = FDMC3P_F2CS(adc_syncRank2);
    PrvMc3p_DtcUpdatePolarity(h, ((FdMc3pTrapData*)(data))->cBus_Q15, 3);
  } else {
    ((FdMc3pSvmData*)(data))->vBus_Q15 = FDMC3P_F2VS(sil_input.vcc);
  }
}
void FdMc3p_MC3P1_WritePhaseState(FdMc3pHandle* h, FdMc3pPhaseState state_u, FdMc3pPhaseState state_v, FdMc3pPhaseState state_w) {
  const auto outU = mc3pFaulted ? FdMc3pPhaseState_Float : state_u;
  const auto outV = mc3pFaulted ? FdMc3pPhaseState_Float : state_v;
  const auto outW = mc3pFaulted ? FdMc3pPhaseState_Float : state_w;
  sil_input.drive[0]   = (outU != FdMc3pPhaseState_Float) ? 1 : 0;
  sil_input.drive[1]   = (outV != FdMc3pPhaseState_Float) ? 1 : 0;
  sil_input.drive[2]   = (outW != FdMc3pPhaseState_Float) ? 1 : 0;
  if (sil_input.drive[0] || sil_input.drive[1] || sil_input.drive[2]) h->deferOutputs = false;
  MC3P1_phase_state[0] = outU;
  MC3P1_phase_state[1] = outV;
  MC3P1_phase_state[2] = outW;
}
void FdMc3p_MC3P1_WritePhaseDuty(FdMc3pHandle* h, int16_t dutyU_Q15, int16_t dutyV_Q15, int16_t dutyW_Q15) {
  if (mc3pFaulted) {
    sil_input.duty[0] = 0;
    sil_input.duty[1] = 0;
    sil_input.duty[2] = 0;
    return;
  }
  dutyU_Q15     = MC3P_SATURATE(dutyU_Q15, h->minDuty, h->maxDuty);
  dutyV_Q15     = MC3P_SATURATE(dutyV_Q15, h->minDuty, h->maxDuty);
  dutyW_Q15     = MC3P_SATURATE(dutyW_Q15, h->minDuty, h->maxDuty);
  float duty[3] = {((float)dutyU_Q15 / 32768.0f), ((float)dutyV_Q15 / 32768.0f), ((float)dutyW_Q15 / 32768.0f)};
  for (int i = 0; i < 3; i++) {
    if (MC3P1_phase_state[i] == FdMc3pPhaseState_LOn) {
      duty[i] = 0;
    } else if (MC3P1_phase_state[i] == FdMc3pPhaseState_HOn) {
      duty[i] = 1;
    }
    sil_input.duty[i] = duty[i];
  }
}
void FdMc3p_MC3P1_SwFault(FdMc3pHandle* h) {
  mc3pFaulted = true;
  h->deferOutputs = false;
  h->dutyU = 0;
  h->dutyV = 0;
  h->dutyW = 0;
  h->sectorLast = FdMc3pSector_Float;
  h->mode = FdMc3pMode_None;
  sil_input.drive[0] = 0;
  sil_input.drive[1] = 0;
  sil_input.drive[2] = 0;
  sil_input.duty[0] = 0;
  sil_input.duty[1] = 0;
  sil_input.duty[2] = 0;
  MC3P1_phase_state[0] = FdMc3pPhaseState_Float;
  MC3P1_phase_state[1] = FdMc3pPhaseState_Float;
  MC3P1_phase_state[2] = FdMc3pPhaseState_Float;
}
void FdMc3pStatic_EmergencyShutdown(void) {
  FdMc3p_MC3P1_SwFault(&MC3P1);
}

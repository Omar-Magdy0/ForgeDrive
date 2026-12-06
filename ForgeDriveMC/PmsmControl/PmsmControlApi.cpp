#include "Atomic.h"
#include "PmsmControl.h"
#include "qmath.h"
#include <cstdint>
PmsmErr PmsmControl::SetSetpoint(Setpoint sp) {
  if (sp.mechMode == MechMode_Unspecified) { sp.mechMode = control.mechMode; }
  switch (sp.mechMode) {
  case MechMode_Speed: {
    const auto      omegaSp_Q15 = Fd::FToQ15<int32_t>(sp.val / (2.0f * Fd::Pi));
    Fd::AtomicGuard guard;
    state.omegaSp_Q15 = omegaSp_Q15;
    control.mechMode  = sp.mechMode;
    break;
  }
  case MechMode_Position: {
    const auto      thetaSp_Q31 = Fd::FToQ31<int64_t>(sp.val / (2.0f * Fd::Pi));
    Fd::AtomicGuard guard;
    state.thetaSp_Q31 = thetaSp_Q31;
    control.mechMode  = sp.mechMode;
    break;
  }
  case MechMode_Torque: {
    const auto      eTorqueSp_Q15 = Fd::FToQ15(Torque2ETorque(sp.val, control.invKt) / FDMC3P_CS_SCALE);
    Fd::AtomicGuard guard;
    state.eTorqueSp_Q15 = eTorqueSp_Q15;
    control.mechMode    = sp.mechMode;
    break;
  }
  default: return PmsmErr_ConfigBad;
  }
  return PmsmErr_Ok;
}
Setpoint PmsmControl::GetSetpoint() const {
  switch (control.mechMode) {
  case MechMode_Speed: return {Fd::Q15ToF(state.omegaSp_Q15) * (2.0f * Fd::Pi), control.mechMode};
  case MechMode_Position: return {Fd::Q31ToF(state.thetaSp_Q31) * (2.0f * Fd::Pi), control.mechMode};
  case MechMode_Torque: return {eTorque2Torque(Fd::Q15ToF(state.eTorqueSp_Q15) * FDMC3P_CS_SCALE, control.invKt), control.mechMode};
  default: return {0.0f, control.mechMode};
  }
}
// Configuration
PmsmErr PmsmControl::SetModel(PmsmModel m) {
  if (control.mcMode != McMode_Idle) { return PmsmErr_ConfigNotAllowed; }
  model = m;
  ModelUpdate();
  return PmsmErr_Ok;
}
PmsmModel PmsmControl::GetModel() const { return model; }
PmsmErr   PmsmControl::SetControlMode(ControlMode mode) {
  Fd::AtomicGuard guard;
  if (mode.mcMode != McMode_Idle && control.mcMode != McMode_Idle) { return PmsmErr_ConfigNotAllowed; }
  SetControlMode(mode.mcMode);
  control.mechMode = mode.mechMode;
  return PmsmErr_Ok;
}
ControlMode PmsmControl::GetControlMode() const { return {control.mcMode, control.mechMode}; }
PmsmErr     PmsmControl::SetConfigPwm(ConfigPwm cfg) {
  if (control.mcMode == McMode_Scomm) { return PmsmErr_ConfigNotAllowed; } // don't allow pwm reconfiguring during self commissioning
  if (cfg.pwm_hz > maxPwm_hz || cfg.pwm_hz < minPwm_hz) { return PmsmErr_ConfigBad; }
  if (cfg.deadtime_ns > maxDt || cfg.deadtime_ns < minDt) { return PmsmErr_ConfigBad; }
  if (cfg.minDuty < 0 || cfg.minDuty > 1) { return PmsmErr_ConfigBad; }
  if (cfg.minDuty > cfg.maxDuty) { return PmsmErr_ConfigBad; }
  PwmConfigUpdate(cfg);
  return PmsmErr_Ok;
}
ConfigPwm PmsmControl::GetConfigPwm() const {
  ConfigPwm cfg;
  cfg.deadtime_ns            = mc3p.config.deadtime_ns;
  cfg.maxDuty                = (float)mc3p.config.maxDuty;
  cfg.minDuty                = (float)mc3p.config.minDuty;
  cfg.pwm_hz                 = mc3p.config.pwm_hz;
  cfg.dtcActive              = mc3p.config.dtcActive;
  cfg.dtcThresh              = mc3p.config.dtcThresh;
  const int32_t dutySpan_Q15 = (int32_t)mc3p.maxDuty - mc3p.minDuty - (mc3p.config.dtcActive ? 2 * mc3p.dtcComp_Q15 : 0);
  cfg.maxModIdx              = (dutySpan_Q15 > 0) ? ((float)focState.maxMod_Q15 / dutySpan_Q15) * Fd::Sqrt3 : 0.0f;
  return cfg;
}
PmsmErr PmsmControl::SetConfigAnalog(ConfigAnalog cfg) {
  if (control.mcMode != McMode_Idle || mc3p.mode != FdMc3pMode_None) { return PmsmErr_ConfigNotAllowed; }
  int16_t scale[FDMC3P_SYNC_CHANNELS_MAX][2];
  FdMc3p_ScaleCompute(FdMc3pSync_VsBus, cfg.vsBus.gain, cfg.vsBus.offset, scale[FdMc3pSync_VsBus]);
  FdMc3p_ScaleCompute(FdMc3pSync_VsU, cfg.vsU.gain, cfg.vsU.offset, scale[FdMc3pSync_VsU]);
  FdMc3p_ScaleCompute(FdMc3pSync_VsV, cfg.vsV.gain, cfg.vsV.offset, scale[FdMc3pSync_VsV]);
  FdMc3p_ScaleCompute(FdMc3pSync_VsW, cfg.vsW.gain, cfg.vsW.offset, scale[FdMc3pSync_VsW]);
  FdMc3p_ScaleCompute(FdMc3pSync_CsU, cfg.csU_csBus.gain, cfg.csU_csBus.offset, scale[FdMc3pSync_CsU]);
  FdMc3p_ScaleCompute(FdMc3pSync_CsV, cfg.csV.gain, cfg.csV.offset, scale[FdMc3pSync_CsV]);
  FdMc3p_ScaleCompute(FdMc3pSync_CsW, cfg.csW.gain, cfg.csW.offset, scale[FdMc3pSync_CsW]);
  {
    Fd::AtomicGuard guard;
    FdMc3p_ScaleSet(&mc3p, FdMc3pSync_VsBus, scale[FdMc3pSync_VsBus]);
    FdMc3p_ScaleSet(&mc3p, FdMc3pSync_VsU, scale[FdMc3pSync_VsU]);
    FdMc3p_ScaleSet(&mc3p, FdMc3pSync_VsV, scale[FdMc3pSync_VsV]);
    FdMc3p_ScaleSet(&mc3p, FdMc3pSync_VsW, scale[FdMc3pSync_VsW]);
    FdMc3p_ScaleSet(&mc3p, FdMc3pSync_CsU, scale[FdMc3pSync_CsU]);
    FdMc3p_ScaleSet(&mc3p, FdMc3pSync_CsV, scale[FdMc3pSync_CsV]);
    FdMc3p_ScaleSet(&mc3p, FdMc3pSync_CsW, scale[FdMc3pSync_CsW]);
    mc3p.config.offsetCalib = cfg.offsetCalib;
  }
  return PmsmErr_Ok;
}
ConfigAnalog PmsmControl::GetConfigAnalog() const {
  ConfigAnalog cfg;
  FdMc3p_ScaleGet(&mc3p, FdMc3pSync_VsBus, &cfg.vsBus.gain, &cfg.vsBus.offset);
  FdMc3p_ScaleGet(&mc3p, FdMc3pSync_VsU, &cfg.vsU.gain, &cfg.vsU.offset);
  FdMc3p_ScaleGet(&mc3p, FdMc3pSync_VsV, &cfg.vsV.gain, &cfg.vsV.offset);
  FdMc3p_ScaleGet(&mc3p, FdMc3pSync_VsW, &cfg.vsW.gain, &cfg.vsW.offset);
  FdMc3p_ScaleGet(&mc3p, FdMc3pSync_CsU, &cfg.csU_csBus.gain, &cfg.csU_csBus.offset);
  FdMc3p_ScaleGet(&mc3p, FdMc3pSync_CsV, &cfg.csV.gain, &cfg.csV.offset);
  FdMc3p_ScaleGet(&mc3p, FdMc3pSync_CsW, &cfg.csW.gain, &cfg.csW.offset);
  cfg.offsetCalib = mc3p.config.offsetCalib;
  return cfg;
}
PmsmErr PmsmControl::SetPid(Pid pid) {
  auto update = [&](auto& controller) {
    const auto      gains = controller.GainCompute(pid.kp, pid.ki, pid.kd);
    Fd::AtomicGuard guard;
    controller.GainUpdate(gains);
  };
  switch (pid.type) {
  case PidType_CD: update(focState.pidCD); break;
  case PidType_CQ: update(focState.pidCQ); break;
  case PidType_Position: update(control.pidPosition); break;
  case PidType_Speed: update(control.pidSpeed); break;
  default: return PmsmErr_ConfigBad;
  }
  return PmsmErr_Ok;
}
Pid PmsmControl::GetPid(PidType n) const {
  Pid pid{};
  switch (n) {
  case PidType_CD: focState.pidCD.GetGain(pid.kp, pid.ki, pid.kd); break;
  case PidType_CQ: focState.pidCQ.GetGain(pid.kp, pid.ki, pid.kd); break;
  case PidType_Position: control.pidPosition.GetGain(pid.kp, pid.ki, pid.kd); break;
  case PidType_Speed: control.pidSpeed.GetGain(pid.kp, pid.ki, pid.kd); break;
  default: break;
  }
  pid.type = n;
  return pid;
}
PmsmErr PmsmControl::SetConfigScomm(ConfigScomm cfg) {
  if (control.mcMode != McMode_Idle) { return PmsmErr_ConfigNotAllowed; }
  const float   maxV  = FDMC3P_VS_SCALE * (32767.0f / 32768.0f);
  const int32_t hfi   = f2vs(Fd::Clamp(cfg.hfiVinj, 0.0f, maxV));
  const int32_t maxDc = INT16_MAX - hfi;
  const int32_t minDc = INT16_MIN + hfi;
  const int32_t dc    = Fd::Clamp((int32_t)f2vs(Fd::Clamp(cfg.dcVinj, -maxV, maxV)), minDc, maxDc);
  if (cfg.hfiN == 0) cfg.hfiN = 10;
  cfg.sampleCycles = Fd::Clamp(cfg.sampleCycles, 0, UINT16_MAX / cfg.hfiN);
  cfg.hfiVinj      = vs2f(hfi);
  cfg.dcVinj       = vs2f(dc);
  scommCfg         = cfg;
  return PmsmErr_Ok;
}
ConfigScomm PmsmControl::GetConfigScomm() const { return scommCfg; }
// Status and Error
MechTele PmsmControl::GetMechTele() const {
  int64_t theta_Q31;
  int32_t omega_Q15;
  int16_t cQ_Q15;
  float   invKt;
  {
    Fd::AtomicGuard guard;
    theta_Q31 = state.theta_Q31;
    omega_Q15 = state.omega_Q15;
    cQ_Q15    = focState.cQ_Q15;
    invKt     = control.invKt;
  }
  MechTele ret{};
  ret.theta  = Fd::Q31ToF(theta_Q31) * (2.0f * Fd::Pi);
  ret.omega  = Fd::Q15ToF(omega_Q15) * (2.0f * Fd::Pi);
  ret.torque = eTorque2Torque(Fd::Q15ToF(cQ_Q15) * FDMC3P_CS_SCALE, invKt);
  return ret;
}
ElecTele PmsmControl::GetElecTele() const {
  uint16_t vBus_Q15;
  int32_t  cBus_Q15;
  uint16_t cMag_UQ15;
  int32_t  power_Q30;
  int16_t  eTheta_Q15;
  {
    Fd::AtomicGuard guard;
    vBus_Q15   = state.vBus_Q15;
    cBus_Q15   = state.cBus_Q15;
    cMag_UQ15  = state.cMag_UQ15;
    power_Q30  = state.power_Q30;
    eTheta_Q15 = state.eTheta_Q15;
  }
  ElecTele ret{};
  ret.vBus   = Fd::UQ15ToF(vBus_Q15) * FDMC3P_VS_SCALE;
  ret.cBus   = Fd::Q15ToF(cBus_Q15) * FDMC3P_CS_SCALE;
  ret.cMag   = Fd::UQ15ToF(cMag_UQ15) * FDMC3P_CS_SCALE;
  ret.power  = (power_Q30 / (float)(1 << 30)) * FDMC3P_VS_SCALE * FDMC3P_CS_SCALE;
  ret.eTheta = Fd::Q15ToRad(eTheta_Q15);
  return ret;
}
FocTele PmsmControl::GetFocTele() const {
  int16_t  dSp_Q15, qSp_Q15;
  int16_t  cD_Q15, cQ_Q15;
  int16_t  vD_Q15, vQ_Q15;
  ElecMode elecMode;
  {
    Fd::AtomicGuard guard;
    dSp_Q15  = focState.dSp_Q15;
    qSp_Q15  = focState.qSp_Q15;
    cD_Q15   = focState.cD_Q15;
    cQ_Q15   = focState.cQ_Q15;
    vD_Q15   = focState.vD_Q15;
    vQ_Q15   = focState.vQ_Q15;
    elecMode = control.elecMode;
  }
  const float spScale = (elecMode == ElecMode_Current) ? FDMC3P_CS_SCALE : FDMC3P_VS_SCALE;
  FocTele     ret{};
  ret.dSp = Fd::Q15ToF(dSp_Q15) * spScale;
  ret.qSp = Fd::Q15ToF(qSp_Q15) * spScale;
  ret.cD  = Fd::Q15ToF(cD_Q15) * FDMC3P_CS_SCALE;
  ret.cQ  = Fd::Q15ToF(cQ_Q15) * FDMC3P_CS_SCALE;
  ret.vD  = Fd::Q15ToF(vD_Q15) * FDMC3P_VS_SCALE;
  ret.vQ  = Fd::Q15ToF(vQ_Q15) * FDMC3P_VS_SCALE;
  return ret;
}
PmsmErr PmsmControl::ClearFault() {
  state.fault = (uint32_t)PmsmFault_Ok;
  return PmsmErr_Ok;
}
uint32_t PmsmControl::GetFault() const { return state.fault; }
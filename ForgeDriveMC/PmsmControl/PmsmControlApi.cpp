#include "PmsmControl.h"
#include "qmath.h"
#include <cstdint>
PmsmErr PmsmControl::SetSetpoint(Setpoint sp) {
  if (sp.mechMode != MechMode_Unspecified) {
    if (sp.mechMode < MechMode_Torque || sp.mechMode > MechMode_Position) { return PmsmErr_ConfigBad; }
    control.mechMode = sp.mechMode;
  }
  switch (control.mechMode) {
  case MechMode_Speed: state.omegaSp_Q15 = Fd::FToQ15<int32_t>(sp.val / (2.0f * Fd::Pi)); break;
  case MechMode_Position: state.thetaSp_Q31 = Fd::FToQ31<int64_t>(sp.val / (2.0f * Fd::Pi)); break;
  case MechMode_Torque: state.eTorqueSp_Q15 = Fd::FToQ15(Torque2ETorque(sp.val, control.invKt) / FDMC3P_CS_SCALE); break;
  default: break;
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
  this->model = m;
  ModelUpdate();
  return PmsmErr_Ok;
}
PmsmModel PmsmControl::GetModel() const { return model; }
PmsmErr   PmsmControl::SetControlMode(ControlMode mode) {
  if (mode.mcMode != McMode_Idle && control.mcMode != McMode_Idle) { return PmsmErr_ConfigNotAllowed; }
  uint32_t mask = FdDrv_AtomicStart();
  SetControlMode(mode.mcMode);
  control.mechMode = mode.mechMode;
  FdDrv_AtomicEnd(mask);
  return PmsmErr_Ok;
}
ControlMode PmsmControl::GetControlMode() const { return {control.mcMode, control.mechMode}; }
PmsmErr     PmsmControl::SetConfigPwm(ConfigPwm cfg) {
  if (control.mcMode == McMode_Scomm) { return PmsmErr_ConfigNotAllowed; } // don't allow pwm reconfiguring during self commissioning
  if (cfg.pwm_hz > conf.maxPwm_hz || cfg.pwm_hz < conf.minPwm_hz) { return PmsmErr_ConfigBad; }
  if (cfg.deadtime_ns > conf.maxDeadtime_ns || cfg.deadtime_ns < conf.minDeadtime_ns) { return PmsmErr_ConfigBad; }
  if (cfg.minDuty < 0 || cfg.minDuty > 1) { return PmsmErr_ConfigBad; }
  if (cfg.minDuty > cfg.maxDuty) { return PmsmErr_ConfigBad; }
  uint32_t mask = FdDrv_AtomicStart(); // Atomic operation we do this quick
  PwmConfigUpdate(cfg);
  FdDrv_AtomicEnd(mask);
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
  if (control.mcMode != McMode_Idle || mc3p.mode != FdMc3pMode_None) {
    return PmsmErr_ConfigNotAllowed;
  } // don't allow pwm reconfiguring during self commissioning
  FdMc3p_ScaleSet(&mc3p, FdMc3pSync_VsBus, cfg.vsBus.gain, cfg.vsBus.offset);
  FdMc3p_ScaleSet(&mc3p, FdMc3pSync_VsU, cfg.vsU.gain, cfg.vsU.offset);
  FdMc3p_ScaleSet(&mc3p, FdMc3pSync_VsV, cfg.vsV.gain, cfg.vsV.offset);
  FdMc3p_ScaleSet(&mc3p, FdMc3pSync_VsW, cfg.vsW.gain, cfg.vsW.offset);
  FdMc3p_ScaleSet(&mc3p, FdMc3pSync_CsU, cfg.csU_csBus.gain, cfg.csU_csBus.offset);
  FdMc3p_ScaleSet(&mc3p, FdMc3pSync_CsV, cfg.csV.gain, cfg.csV.offset);
  FdMc3p_ScaleSet(&mc3p, FdMc3pSync_CsW, cfg.csW.gain, cfg.csW.offset);
  mc3p.config.offsetCalib = cfg.offsetCalib;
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
  uint32_t mask = FdDrv_AtomicStart();
  switch (pid.type) {
  case PidType_CD: focState.pidCD.GainUpdate(pid.kp, pid.ki, pid.kd); break;
  case PidType_CQ: focState.pidCQ.GainUpdate(pid.kp, pid.ki, pid.kd); break;
  case PidType_Position: control.pidPosition.GainUpdate(pid.kp, pid.ki, pid.kd); break;
  case PidType_Speed: control.pidSpeed.GainUpdate(pid.kp, pid.ki, pid.kd); break;
  default: break;
  }
  FdDrv_AtomicEnd(mask);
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
  const float maxV    = FDMC3P_VS_SCALE * (32767.0f / 32768.0f);
  cfg.hfiVinj         = Fd::Clamp(cfg.hfiVinj, 0.0f, maxV);
  cfg.dcVinj          = Fd::Clamp(cfg.dcVinj, -maxV, maxV);
  const int32_t hfi   = f2vs(cfg.hfiVinj);
  const int32_t maxDc = INT16_MAX - hfi;
  const int32_t minDc = INT16_MIN + hfi;
  const int32_t dc    = Fd::Clamp((int32_t)f2vs(cfg.dcVinj), minDc, maxDc);
  if (cfg.hfiN != 0) { cfg.sampleCycles = Fd::Clamp(cfg.sampleCycles, 0, UINT16_MAX / cfg.hfiN); }
  cfg.hfiVinj = vs2f(hfi);
  scommCfg    = cfg;
  return PmsmErr_Ok;
}
ConfigScomm PmsmControl::GetConfigScomm() const { return scommCfg; }
// Status and Error
PmsmErr PmsmControl::ClearFault() {
  state.fault = (uint32_t)PmsmFault_Ok;
  return PmsmErr_Ok;
}
uint32_t PmsmControl::GetFault() const { return state.fault; }
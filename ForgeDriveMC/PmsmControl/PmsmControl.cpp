#include "PmsmControl.h"
#include "Atomic.h"
#include "Mc3p.h"
#include "PosDriver/PosDriver.h"
#include "qmath.h"
PmsmControl::PmsmControl(void (*_onFault)(void*, PmsmFault), const ConfigGen& _conf, PosDriver& position) : position(&position), onFault(_onFault) {
  Fd::AtomicGuard guard;
  control.maxCMag_UQ15  = Fd::FToUQ15(Fd::Abs(_conf.maxCMag / FDMC3P_CS_SCALE));
  control.tripCMag_UQ15 = Fd::FToUQ15(Fd::Abs(_conf.tripCMag / FDMC3P_CS_SCALE));
  control.tripCBus_UQ15 = Fd::FToUQ15(Fd::Abs(_conf.tripCBus / FDMC3P_CS_SCALE));
  control.minVBus_UQ15  = Fd::FToUQ15(Fd::Abs(_conf.minVBus / FDMC3P_VS_SCALE));
  control.maxVBus_UQ15  = Fd::FToUQ15(Fd::Abs(_conf.maxVBus / FDMC3P_VS_SCALE));
  if (control.minVBus_UQ15 == 0) control.minVBus_UQ15 = Fd::FToUQ15(0.05f);
  if (control.maxVBus_UQ15 == 0) control.maxVBus_UQ15 = Fd::FToUQ15(0.25f);
  xTicksPeriod_ns = 1'000'000'000 / _conf.xtick_hz;
  posRate         = _conf.posRate;
  maxDt           = _conf.maxDeadtime_ns;
  minDt           = _conf.minDeadtime_ns;
  maxPwm_hz       = _conf.maxPwm_hz;
  minPwm_hz       = _conf.minPwm_hz;
};
PmsmErr PmsmControl::Init() {
  pTicks.store(0);
  xTicks.store(0);
  state.fault    = PmsmFault_Ok;
  control.mcMode = McMode_Idle;
  ModelUpdate();
  ScommInit();
  FocInit();
  /* hardware initialization */
  position->Init();
  Mc3p::Init();
  Mc3p::WriteFloat();
  return position->Read().valid ? PmsmErr_Ok : PmsmErr_NotInitialized;
};
void PmsmControl::ModelUpdate() {
  const float     kt = model.flux_wb * model.polePairs;
  Fd::AtomicGuard guard;
  control.invKt = (kt != 0.0f) ? (1.0f / kt) : 0.0f;
}
bool PmsmControl::BindPosition(PosDriver& next) {
  Fd::AtomicGuard guard;
  if (control.mcMode != McMode_Idle || next.PolePairs() != model.polePairs || !next.Read().Ready()) return false;
  position = &next;
  return true;
}
bool PmsmControl::FeedbackReady(MechMode mode) const {
  return FeedbackReady(mode, position->Read());
}
bool PmsmControl::FeedbackReady(MechMode mode, const PosDriver::Feedback& sample) {
  if (mode != MechMode_Torque && mode != MechMode_Position && mode != MechMode_Speed) return false;
  return sample.Ready() && (mode != MechMode_Position || sample.referenced) &&
         (mode == MechMode_Torque || (sample.measured && sample.speedReady));
}
void PmsmControl::XmcLoop() {
  position->XTick(xTicksPeriod_ns);
  const auto sample = position->Read();
  {
    Fd::AtomicGuard guard;
    state.theta_Q31 = sample.theta_Q31;
    state.omega_Q15 = sample.omega_Q15;
  }
  xTicks.store(xTicks.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
  if (control.mcMode != McMode_Idle && !FeedbackReady(control.mechMode, sample)) return;
  switch (control.mcMode) {
  case McMode_Foc: return FocXmcLoop();
  case McMode_Scomm: return ScommXmcLoop();
  default: break;
  }
}
void PmsmControl::PwmConfigUpdate(ConfigPwm cfg) {
  Fd::AtomicGuard guard;
  auto&           mc3p    = Mc3p::Handle();
  pTickPeriod_ns          = static_cast<uint32_t>(1'000'000'000 / static_cast<float>(cfg.pwm_hz));
  mc3p.config.pwm_hz      = cfg.pwm_hz;
  mc3p.config.deadtime_ns = cfg.deadtime_ns;
  mc3p.config.minDuty     = cfg.minDuty;
  mc3p.config.maxDuty     = cfg.maxDuty;
  mc3p.config.dtcThresh   = cfg.dtcThresh;
  mc3p.config.dtcActive   = cfg.dtcActive;
  Mc3p::ReconfigurePwm();
  const int32_t dutySpan_Q15 = (int32_t)mc3p.maxDuty - mc3p.minDuty - (mc3p.config.dtcActive ? 2 * mc3p.dtcComp_Q15 : 0);
  focState.maxMod_Q15        = (dutySpan_Q15 > 0) ? roundf(cfg.maxModIdx * Fd::InvSqrt3 * dutySpan_Q15) : 0;
}
void PmsmControl::PwmLoop() {
  position->PwmTick(pTickPeriod_ns);
  Mc3p::ReadSync(&eSyncMeas);
  if (control.mcMode != McMode_Idle && !FeedbackReady(control.mechMode)) {
    Fd::AtomicGuard guard;
    SetControlMode(McMode_Idle);
  }
  switch (control.mcMode) {
  case McMode_Idle: Mc3p::WriteFloat(); break;
  case McMode_Foc: FocPwmLoop(); break;
  case McMode_Scomm: ScommPwmLoop(); break;
  default: break;
  }
  pTicks.store(pTicks.load(std::memory_order_relaxed) + 1, std::memory_order_relaxed);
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
void PmsmControl::TaskLoop() {
  for (auto task : tasks) {
    if (task != nullptr) (this->*task)();
  }
}
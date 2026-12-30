#include "Sys.h"
#include "AbfTx.h"
#include "Drv.h"
#include "Fdmc.npb.h"
#include "Fdmc.rpc.h"
#include "Mc3p.h"
#include "Rpc.h"
#include "Timer.h"
#include <stdalign.h>
#include <stddef.h>
extern "C" void FdDrv_OnFatalFault(void) {
  Fd::MC3P1::EmergencyShutdown();
}
static_assert(Daq::MaxPayload == ABF_MAX_PAYLOAD);
static AbfTx    tx;
static uint32_t pendingPwmRate = 0;
static FdAtomicBool controlReady{};
static bool controlInitialized = false;
static bool recovering = false;
// Called by lcom. Pause publication until all queued old-rate samples
// have been sent. The hardware tick continues during the pause.
PmsmErr Sys::SetConfigPwm(ConfigPwm cfg) {
  Fd::AtomicGuard guard;
  const auto      old = pmsm1.GetConfigPwm().pwm_hz;
  const auto      err = pmsm1.SetConfigPwm(cfg);
  if (err == PmsmErr_Ok && old != cfg.pwm_hz) pendingPwmRate = pmsm1.GetConfigPwm().pwm_hz;
  return err;
}
extern "C" {
#if configUSE_TICK_HOOK
static_assert(1000U % configTICK_RATE_HZ == 0, "Driver tick updates require whole milliseconds");
void vApplicationTickHook(void) { FdDrv_IncTick(portTICK_PERIOD_MS); }
#endif
void vApplicationStackOverflowHook(TaskHandle_t task, char* name) {
  (void)task;
  (void)name;
  taskDISABLE_INTERRUPTS();
  for (;;) {}
}
void FdMc3pInst_Event(MC3P1, OnSyncScan)() {
  auto&    pm    = Sys::pmsm1;
  uint32_t start = FdDrv_CCnt();
  pm.PwmLoop();
  uint32_t elapsed = FdDrv_CCnt() - start;
  (void)elapsed;
  Fd::AtomicGuard guard;
  if (!pendingPwmRate) pwmCodec.Push({pm.focState.cD_Q15, pm.focState.cQ_Q15, pm.focState.vD_Q15, pm.focState.vQ_Q15, pm.state.eTheta_Q15}, pm.pTicks.load());
}
void FdMc3pInst_Event(MC3P1, OnBgScan)() {}
void FdTimerInst_Event(TIMERxMC, OnPeriod)() {
  auto& pm = Sys::pmsm1;
  pm.XmcLoop();
  xmcCodec.Push({pm.state.vBus_Q15, pm.state.theta_Q31, pm.state.omega_Q15});
}
void FdTimerInst_Event(TIMERxMC, OnChannel)(unsigned int) {}
#if defined(FDMC_POSITION_Hall)
void FdHallInst_Event(Hall1, OnChange)(uint8_t previous, uint8_t current, uint32_t elapsedUs) {
  Sys::position.HallChange(previous, current, elapsedUs);
}
void FdHallInst_Event(Hall1, OnCommutation)() { Sys::position.Commutate(); }
#elif defined(FDMC_POSITION_Encoder)
void FdEncoderInst_Event(Encoder1, OnIndex)(uint16_t count) { Sys::position.Index(count); }
#endif
}
// dispatch incoming rpc command and respond
inline void RpcHandle(etl::span<unsigned char> data) {
  size_t                             toWrite = 0;
  alignas(max_align_t) unsigned char argStack[Fdmc::MaxArgStructSz];
  alignas(max_align_t) unsigned char retStack[Fdmc::MaxRetStructSz];
  Rpc::DispatchStack                 stack = {0, 0, argStack, retStack};
  Sys::rpcServer.Dispatch(data, {tx.Payload(), ABF_MAX_PAYLOAD}, stack, toWrite);
  if (toWrite) tx.Prepare(AbfId_Rpc, toWrite);
}
// Sys:: Definitions --------------
StaticTask_t     Sys::lcomBuf{};
StaticTask_t     Sys::ctrlBuf{};
StackType_t      Sys::lcomStack[]{};
StackType_t      Sys::ctrlStack[384]{};
#if defined(FDMC_POSITION_Encoder)
MotorPosition Sys::position({.indexReference = true});
#else
MotorPosition Sys::position({});
#endif
PmsmControl Sys::pmsm1(onPmsmFault, configGen, position);
TaskHandle_t     Sys::lcomHandle = nullptr;
TaskHandle_t     Sys::ctrlHandle = nullptr;
Rpc::RpcServer<> Sys::rpcServer(Fdmc::registry);
void             FrameHandle(unsigned char id, etl::span<unsigned char> data) {
  switch (id) {
  case AbfId_Rpc: return RpcHandle(data);
  case AbfId_DaqStream: return;
  default: return;
  }
}
void onPmsmFault(void*, PmsmFault err) {}
// Alternate streams, stopping on backpressure or after both report idle.
static void DrainDaq(uint32_t now, Daq::Payload& out, bool& pwmTurn) {
  unsigned idle = 0;
  for (unsigned budget = 12; budget && !Sys::daqError && !tx.length && idle < 2; --budget) {
    if (pendingPwmRate && !pwmCodec.Size()) {
      Fd::AtomicGuard guard;
      if (pwmCodec.SetSampleRate(pendingPwmRate)) pendingPwmRate = 0;
    }
    const auto event = pwmTurn ? pwmCodec.Process(now, out) : xmcCodec.Process(now, out);
    pwmTurn          = !pwmTurn;
    if (event == Daq::CodecEvent::None) {
      ++idle;
      continue;
    }
    if (event == Daq::CodecEvent::Error || !tx.Prepare(AbfId_DaqCodec, out.size())) {
      Sys::daqError = true;
      break;
    }
    idle = 0;
    if (!tx.Send<Usb>()) break;
  }
}
void lcom(void* _ctx) {
  Usb::Init();
  TickType_t             last_wake   = xTaskGetTickCount();
  constexpr unsigned int LCOM_PERIOD = 1; // 1ms
  constexpr TickType_t   period      = pdMS_TO_TICKS(LCOM_PERIOD);
  static unsigned char   rxBuf[ABF_MAX_PAYLOAD];
  AbfReader              frameReader;
  AbfRead                frame;
  frame.bBuf   = rxBuf;
  frame.bBufSz = sizeof(rxBuf);
  Abf_InitReader(&frameReader);
  void *       r1 = nullptr, *r2 = nullptr;
  uint16_t     c1 = 0, c2 = 0;
  size_t       consumed = 0;
  bool         pwmTurn  = true;
  Daq::Payload out(tx.Payload(), ABF_MAX_PAYLOAD);
  for (;;) {
    if (Usb::Connected() && tx.Send<Usb>()) {
      // Keep both RX spans reserved if a reply stalls (the host driver
      // already consumed these bytes from the socket at ReadReserve).
      if (!c1 && !c2 && Usb::ReadAvailable()) Usb::ReadReserve(&r1, &c1, &r2, &c2);
      while (consumed < c1 + c2) {
        const auto* data    = consumed < c1 ? static_cast<unsigned char*>(r1) + consumed : static_cast<unsigned char*>(r2) + (consumed - c1);
        const auto  length  = (consumed < c1 ? c1 : c1 + c2) - consumed;
        const auto  event   = Abf_Read(&frameReader, data, length, &frame);
        consumed           += frame.pos;
        if (event == AbfReadEvent_Frame) {
          const auto h = Abf_HdrDecode(frame.hdr);
          FrameHandle(h.id, {frame.bBuf, h.sz});
          if (!tx.Send<Usb>()) break;
        }
      }
      if (consumed && consumed == c1 + c2) {
        Usb::ReadCommit(consumed);
        consumed = c1 = c2 = 0;
      }
      DrainDaq(xTaskGetTickCount() * portTICK_PERIOD_MS, out, pwmTurn);
    }
    vTaskDelayUntil(&last_wake, period);
  }
}
void ctrl(void* _ctx) {
  TickType_t             last_wake   = xTaskGetTickCount();
  constexpr unsigned int CTRL_PERIOD = 5; // 5ms
  constexpr TickType_t   period      = pdMS_TO_TICKS(CTRL_PERIOD);
  for (;;) {
    if (!controlInitialized) {
      Sys::InitializeControl();
    } else {
      Sys::pmsm1.TaskLoop();
    }
    vTaskDelayUntil(&last_wake, period);
  }
}
ConfigGen Sys::configGen = {.maxPwm_hz      = 40000,
                            .minPwm_hz      = 5000,
                            .maxDeadtime_ns = 1000,
                            .minDeadtime_ns = 300,
                            .maxCMag        = 20,
                            .minVBus        = 30,
                            .maxVBus        = 40,
                            .tripCMag       = 60,
                            .tripCBus       = 60,
                            .xtick_hz       = 4000,
                            .posRate        = 10};
bool Sys::ControlReady() { return FdAtomicBool_Load(&controlReady); }
bool Sys::InitializeControl() {
  if (controlInitialized) return true;
  FdCrashValue status{};
  if (!FdDrv_GetCrashField(FdCrashField_CommonStatus, &status) ||
      status.type != FdCrashValueType_U32 ||
      (status.u32 != FdCrashStatus_NoRecord && status.u32 != FdCrashStatus_Unavailable)) {
    recovering = true;
    return false;
  }
  bool config_ok = true;
  {
    PmsmErr       err[8];
    unsigned char i        = 0;
    ConfigPwm     pwm      = {.pwm_hz = 20000, .deadtime_ns = 600, .minDuty = 0, .maxDuty = 0.95, .maxModIdx = 1.0, .dtcThresh = 0, .dtcActive = false};
    ConfigAnalog  analog   = {.vsBus       = {.offset = 1, .gain = 1},
                              .vsU         = {.offset = 1, .gain = 1},
                              .vsV         = {.offset = 1, .gain = 1},
                              .vsW         = {.offset = 1, .gain = 1},
                              .csU_csBus   = {.offset = 1, .gain = 1},
                              .csV         = {.offset = 1, .gain = 1},
                              .csW         = {.offset = 1, .gain = 1},
                              .offsetCalib = true};
    ConfigScomm   scomm    = {.sampleCycles = 20000, .minSettleTicks = 10000, .hfiN = 20, .dcVinj = 2.5, .hfiVinj = 2};
    PmsmModel     model    = {.res_ohm = 0.1, .indD_h = 0.001, .indQ_h = 0.001, .flux_wb = 1, .inertia_kgm2 = 0.1, .friction_nms = 0.1, .polePairs = position.PolePairs()};
    Pid           pidCD    = {.kp = 0.1, .ki = 0.01, .kd = 0, .type = PidType_CD};
    Pid           pidCQ    = {.kp = 0.1, .ki = 0.01, .kd = 0, .type = PidType_CQ};
    Pid           pidPos   = {.kp = 0.1, .ki = 1e-5, .kd = 1e-5, .type = PidType_Position};
    Pid           pidSpeed = {.kp = 0.1, .ki = 0.5, .kd = 0, .type = PidType_Speed};
    ControlMode   ctrl     = {McMode_Idle, MechMode_Torque};
    pmsm1.SetControlMode(ctrl);
    /*0*/ err[i++] = pmsm1.SetConfigPwm(pwm);
    pwmCodec.SetSampleRate(pmsm1.GetConfigPwm().pwm_hz);
    /*1*/ err[i++] = pmsm1.SetConfigAnalog(analog);
    /*2*/ err[i++] = pmsm1.SetConfigScomm(scomm);
    /*3*/ err[i++] = pmsm1.SetModel(model);
    /*4*/ err[i++] = pmsm1.SetPid(pidCD);
    /*5*/ err[i++] = pmsm1.SetPid(pidCQ);
    /*6*/ err[i++] = pmsm1.SetPid(pidPos);
    /*7*/ err[i++] = pmsm1.SetPid(pidSpeed);
    for (int i = 0; i < 8; i++)
      if (err[i] != PmsmErr_Ok) config_ok = false;
  }
  if (!config_ok) return false;
  Fd::MC3P1::Handle().deferOutputs = recovering;
  pmsm1.Init();
  TimMc::Init(configGen.xtick_hz);
  TimMc::Enable(true);
#if defined(FDMC_POSITION_OpenLoop)
  // Explicit motion command at the composition boundary. Start idle.
  position.SetVelocity(0);
#else
  if (!recovering && pmsm1.SetControlMode({McMode_Foc, MechMode_Torque}) == PmsmErr_Ok) pmsm1.SetSetpoint({5});
#endif
  controlInitialized = true;
  FdAtomicBool_Store(&controlReady, true);
  return true;
}
void Sys::init() {
  Fd::MC3P1::EmergencyShutdown();
  FdDrv_CCntInit();
  xmcCodec.SetSampleRate(configGen.xtick_hz);
  lcomHandle = xTaskCreateStatic(lcom, "lcom", std::size(lcomStack), NULL, LCOM_PRIO, lcomStack, &lcomBuf);
  InitializeControl();
  ctrlHandle = xTaskCreateStatic(ctrl, "ctrl", std::size(ctrlStack), NULL, CTRL_PRIO, ctrlStack, &ctrlBuf);
}

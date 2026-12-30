#pragma once
#include "Daq.h"
#include "PmsmControl/PmsmControl.h"
#include "Rpc.h"
#include "Timer.h"
#include "Usbxch.h"
#include "qmath.h"
//=======================================================
#include <etl/span.h>
#ifdef __cplusplus
extern "C" {
#endif
#include "FreeRTOS.h"
#include "task.h"
#ifdef __cplusplus
}
#endif
#if defined(FDMC_POSITION_Hall)
#include "PosDriver/PosHall.h"
using MotorPosition = PosHall;
#elif defined(FDMC_POSITION_Encoder)
#include "PosDriver/PosEncoder.h"
using MotorPosition = PosEncoder;
#elif defined(FDMC_POSITION_Model)
#include "PosDriver/PosDriverSIL.h"
using MotorPosition = PosModel;
#elif defined(FDMC_POSITION_OpenLoop)
#include "PosDriver/PosOpenLoop.h"
using MotorPosition = PosOpenLoop;
#endif
using Usb                                 = Fd::USB1;
using TimMc                               = Fd::TIMERxMC;
inline constexpr DaqChannel PwmChannels[] = {
    {"Cd", "A", PmsmControl::CScale, 0.0f, DaqComp_Delta, DaqFormat_Int16}, {"Cq", "A", PmsmControl::CScale, 0.0f, DaqComp_Delta, DaqFormat_Int16},
    {"Vd", "V", PmsmControl::VScale, 0.0f, DaqComp_Delta, DaqFormat_Int16}, {"Vq", "V", PmsmControl::VScale, 0.0f, DaqComp_Delta, DaqFormat_Int16},
    {"ETheta", "rad", Fd::TwoPi, 0.0f, DaqComp_Delta, DaqFormat_Int16},
};
inline constexpr DaqChannel XmcChannels[] = {
    {"Vbus", "V", PmsmControl::VScale, 0.0f, DaqComp_Delta, DaqFormat_Int16},
    {"Theta", "rad", Fd::TwoPi, 0.0f, DaqComp_Delta, DaqFormat_Int32},
    {"Omega", "rad/s", float(1 << 16) * Fd::TwoPi, 0.0f, DaqComp_Delta, DaqFormat_Int32},
};
inline constexpr Daq::StreamInfo Streams[] = {
    {{"PWM"}, PwmChannels},
    {{"XMC"}, XmcChannels},
};
// At 40 kHz, six PWM attempts per millisecond cannot sustain five
// channels in 32-row batches. Keep the partial-batch timeout at 2 ms.
inline Daq::StreamCodec<Streams, 0, 256> pwmCodec{Daq::CodecConfig{.samplesPerBlock = 64}};
inline Daq::StreamCodec<Streams, 1, 128> xmcCodec;
void                                     onPmsmFault(void*, PmsmFault err);
class Sys {
  static ConfigGen              configGen;
  static StaticTask_t           lcomBuf;
  static StaticTask_t           ctrlBuf;
  static constexpr unsigned int LCOM_PRIO = 3;
  static constexpr unsigned int CTRL_PRIO = 2;
  // Allow nested nanopb submessage decoding alongside the lcom task state.
  static StackType_t lcomStack[384];
  static StackType_t ctrlStack[384];
public:
  static MotorPosition    position;
  static PmsmControl      pmsm1;
  static void             init();
  static inline bool      daqError = false;
  static PmsmErr          SetConfigPwm(ConfigPwm cfg);
  static TaskHandle_t     lcomHandle;
  static TaskHandle_t     ctrlHandle;
  static Rpc::RpcServer<> rpcServer;
  static bool ControlReady();
  static bool InitializeControl();
};

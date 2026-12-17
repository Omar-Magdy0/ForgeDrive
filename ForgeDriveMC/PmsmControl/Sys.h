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
enum DaqPwmId {
  DaqPwmId_Cd = 0x01,
  DaqPwmId_Cq,
  DaqPwmId_Vd,
  DaqPwmId_Vq,
  DaqPwmId_ETheta,
  DaqPwmId_End,
  DaqPwmId_Stream = 0x01,
};
enum DaqXmcId {
  DaqXmcId_Vbus = 0x01,
  DaqXmcId_Theta,
  DaqXmcId_Omega,
  DaqXmcId_Torque,
  DaqXmcId_End,
  DaqXmcId_Stream = 0x02,
};
using Usb      = Fd::USB1;
using TimMc    = Fd::TIMERxMC;
using PwmCodec = Daq::StreamCodec<int16_t, DaqPwmId_End - 1, 64>;
using XmcCodec = Daq::StreamCodec<int16_t, DaqXmcId_End - 1, 16>;
void                       onPmsmFault(void*, PmsmFault err);
extern const Daq::DaqEntry daqRegistry[];
class Sys {
  static ConfigGen              configGen;
  static StaticTask_t           lcomBuf;
  static StaticTask_t           ctrlBuf;
  static constexpr unsigned int LCOM_PRIO = 3;
  static constexpr unsigned int CTRL_PRIO = 2;
  static StackType_t            lcomStack[256];
  static StackType_t            ctrlStack[128];
public:
  static PmsmControl      pmsm1;
  static void             init();
  static TaskHandle_t     lcomHandle;
  static TaskHandle_t     ctrlHandle;
  static Rpc::RpcServer<> rpcServer;
  static PwmCodec         pwmCodec;
  static XmcCodec         xmcCodec;
};
// Streams

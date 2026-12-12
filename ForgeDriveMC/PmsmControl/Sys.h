#pragma once
#include "Daq.h"
#include "PmsmControl/PmsmControl.h"
#include "Rpc.h"
#include "Timer.h"
#include "Usbxch.h"
#include "qmath.h"
#include <stdio.h>
#include <string.h>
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
using Usb   = Fd::USB1;
using TimMc = Fd::TIMERxMC;
void onPmsmFault(void*, PmsmFault err);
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
};
enum DaqStreamId {
  DaqStreamId_Pwm = 0x01,
  DaqStreamId_Xmc = 0x02,
};
enum DaqPwmId {
  DaqPwmId_Cd = 0x01,
  DaqPwmId_Cq = 0x02,
  DaqPwmId_Vd = 0x03,
  DaqPwmId_Vq = 0x04,
};
enum DaqXmcId {
  DaqXmcId_Vbus   = 0x01,
  DaqXmcId_Theta  = 0x02,
  DaqXmcId_Omega  = 0x03,
  DaqXmcId_Torque = 0x04,
};
// Streams
static DaqStream           pwmStream = {"Pwm", 20000};
static constexpr DaqStream xmcStream = {"Xmc", 4000};
// PWM channels
static constexpr DaqChannel chCd = {"Cd", "A", PmsmControl::CScale, 0.0f, {}, {}};
static constexpr DaqChannel chCq = {"Cq", "A", PmsmControl::CScale, 0.0f, {}, {}};
static constexpr DaqChannel chVd = {"Vd", "V", PmsmControl::VScale, 0.0f, {}, {}};
static constexpr DaqChannel chVq = {"Vq", "V", PmsmControl::VScale, 0.0f, {}, {}};
// XMC channels
static constexpr DaqChannel chVbus  = {"Vbus", "V", PmsmControl::VScale, 0.0f, {}, {}};
static constexpr DaqChannel chTheta = {"Theta", "rad", Fd::TwoPi, 0.0f, {}, {}};
static constexpr DaqChannel chOmega = {"Omega", "rad/s", Fd::TwoPi, 0.0f, {}, {}};
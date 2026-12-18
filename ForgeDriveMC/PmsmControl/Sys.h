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
// Streams

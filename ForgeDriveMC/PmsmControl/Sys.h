#pragma once
#include "PmsmControl/PmsmControl.h"
#include "Timer.h"
#include "Usbxch.h"
#include <stdio.h>
#include <string.h>
//=======================================================
#include "Rpc.h"
#include "fdmc.rpc.h"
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
  static ConfigGen configGen;
  // lcom_begin
  inline static StaticTask_t    lcomBuf;
  inline static StaticTask_t    ctrlBuf;
  static constexpr unsigned int LCOM_PRIO = 3;
  static constexpr unsigned int CTRL_PRIO = 2;
  inline static StackType_t     lcomStack[256];
  inline static StackType_t     ctrlStack[128];
  // lcom_end
public:
  inline static PmsmControl      pmsm1 = PmsmControl(onPmsmFault, configGen);
  static void                    init(void);
  inline static TaskHandle_t     lcomHandle = nullptr;
  inline static TaskHandle_t     ctrlHandle = nullptr;
  inline static Rpc::RpcServer<> rpcServer  = Rpc::RpcServer(Fdmc::registry);
};

#pragma once
#include "Drv.h"
#ifdef __cplusplus
extern "C" {
#endif
void FdAdcCommon_Init(FdDrv* h);
//@% if device.platform == "stm32"
void FdAdcCommon_Settle(void);
//@% endif
#ifdef __cplusplus
}
#endif

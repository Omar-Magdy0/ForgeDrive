#pragma once
#include "Drv.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef enum { FdTimer_Ok = 0, FdTimer_InvalidArgument = 1, FdTimer_OutOfRange = 2 } FdTimerResult;
typedef struct {
} FdTimerHandle;
//@% for inst in Timer.instances
//@% set apiPrefix = "FdTimer_" ~ inst.name ~ "_"
uint32_t /*@ apiPrefix -@*/               Init(FdTimerHandle* h, uint32_t freq);
uint32_t /*@ apiPrefix -@*/               Frequency(FdTimerHandle* h, uint32_t freq);
static inline uint32_t /*@ apiPrefix -@*/ PeriodNs(FdTimerHandle* h, uint32_t ns) {
  if (ns == 0U) return FdTimer_InvalidArgument;
  if (ns > 1000000000U) return FdTimer_OutOfRange;
  return /*@ apiPrefix -@*/ Frequency(h, 1000000000U / ns);
}
uint32_t /*@ apiPrefix -@*/ Enable(FdTimerHandle* h, bool en);
void /*@ apiPrefix -@*/     OnPeriod(void);
void /*@ apiPrefix -@*/     OnChannel(unsigned int channelNum);
extern FdTimerHandle /*@ inst.name @*/;
//@% endfor
#ifdef __cplusplus
}
#endif
//@% from "Gen/Api.j2" import EmitApi, EmitMethod
//@% call(mode, inst) EmitApi("FdTimer", "Timer", Timer.instances)
/*@ EmitMethod(mode, inst, "FdTimer", "Init", "uint32_t freq", ret="uint32_t") @*/
/*@ EmitMethod(mode, inst, "FdTimer", "Frequency", "uint32_t freq", ret="uint32_t") @*/
/*@ EmitMethod(mode, inst, "FdTimer", "PeriodNs", "uint32_t ns", ret="uint32_t") @*/
/*@ EmitMethod(mode, inst, "FdTimer", "Enable", "bool en", ret="uint32_t") @*/
//@% endcall
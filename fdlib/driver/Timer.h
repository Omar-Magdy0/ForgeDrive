#pragma once
#include "Drv.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
} FdTimerHandle;
//@% for inst in Timer.instances
//@% set prefix = "FdTimer_" ~ inst.name ~ "_"
uint32_t /*@ prefix -@*/               Init(FdTimerHandle* h, uint32_t freq);
uint32_t /*@ prefix -@*/               Frequency(FdTimerHandle* h, uint32_t freq);
static inline uint32_t /*@ prefix -@*/ PeriodNs(FdTimerHandle* h, uint32_t ns) {
  if (ns == 0U) return 0;
  return /*@ prefix -@*/ Frequency(h, 1000000000U / ns);
}
uint32_t /*@ prefix -@*/ Enable(FdTimerHandle* h, bool en);
void /*@ prefix -@*/     OnPeriod(void);
void /*@ prefix -@*/     OnChannel(unsigned int channelNum);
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
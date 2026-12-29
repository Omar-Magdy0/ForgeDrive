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
uint32_t /*@ apiPrefix -@*/ Counter(FdTimerHandle* h, uint32_t* value);
uint32_t /*@ apiPrefix -@*/ SetCounter(FdTimerHandle* h, uint32_t value);
uint32_t /*@ apiPrefix -@*/ Reload(FdTimerHandle* h, uint32_t* value);
uint32_t /*@ apiPrefix -@*/ Compare(FdTimerHandle* h, unsigned int channel, uint32_t* value);
uint32_t /*@ apiPrefix -@*/ SetCompare(FdTimerHandle* h, unsigned int channel, uint32_t value);
uint32_t /*@ apiPrefix -@*/ Capture(FdTimerHandle* h, unsigned int channel, uint32_t* value);
uint32_t /*@ apiPrefix -@*/ Channel(FdTimerHandle* h, unsigned int channel, bool en);
uint32_t /*@ apiPrefix -@*/ ChannelEvent(FdTimerHandle* h, unsigned int channel, bool en);
uint32_t /*@ apiPrefix -@*/ UpdateEvent(FdTimerHandle* h, bool en);
//@% if device.platform == "host"
uint32_t /*@ apiPrefix -@*/ Input(FdTimerHandle* h, unsigned int channel, bool high);
uint32_t /*@ apiPrefix -@*/ Output(FdTimerHandle* h, unsigned int channel, bool* high);
//@% endif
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
/*@ EmitMethod(mode, inst, "FdTimer", "Counter", "uint32_t* value", ret="uint32_t", fallback="FdTimer_InvalidArgument") @*/
/*@ EmitMethod(mode, inst, "FdTimer", "SetCounter", "uint32_t value", ret="uint32_t", fallback="FdTimer_InvalidArgument") @*/
/*@ EmitMethod(mode, inst, "FdTimer", "Reload", "uint32_t* value", ret="uint32_t", fallback="FdTimer_InvalidArgument") @*/
/*@ EmitMethod(mode, inst, "FdTimer", "Compare", "unsigned int channel, uint32_t* value", ret="uint32_t", fallback="FdTimer_InvalidArgument") @*/
/*@ EmitMethod(mode, inst, "FdTimer", "SetCompare", "unsigned int channel, uint32_t value", ret="uint32_t", fallback="FdTimer_InvalidArgument") @*/
/*@ EmitMethod(mode, inst, "FdTimer", "Capture", "unsigned int channel, uint32_t* value", ret="uint32_t", fallback="FdTimer_InvalidArgument") @*/
/*@ EmitMethod(mode, inst, "FdTimer", "Channel", "unsigned int channel, bool en", ret="uint32_t", fallback="FdTimer_InvalidArgument") @*/
/*@ EmitMethod(mode, inst, "FdTimer", "ChannelEvent", "unsigned int channel, bool en", ret="uint32_t", fallback="FdTimer_InvalidArgument") @*/
/*@ EmitMethod(mode, inst, "FdTimer", "UpdateEvent", "bool en", ret="uint32_t", fallback="FdTimer_InvalidArgument") @*/
//@% if device.platform == "host"
/*@ EmitMethod(mode, inst, "FdTimer", "Input", "unsigned int channel, bool high", ret="uint32_t") @*/
/*@ EmitMethod(mode, inst, "FdTimer", "Output", "unsigned int channel, bool* high", ret="uint32_t") @*/
//@% endif
//@% endcall
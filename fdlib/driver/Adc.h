#pragma once
#include "Drv.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
  bool pending;
  bool ready;
  unsigned index;
  float* samples;
} FdAdcHandle;
//@% for inst in Adc.instances
//@% set prefix = "FdAdc_" ~ inst.name ~ "_"
extern FdAdcHandle /*@ inst.name @*/;
#define /*@ prefix -@*/ Count /*@ inst.channels | length @*/
bool /*@ prefix -@*/ Trigger(FdAdcHandle* h);
bool /*@ prefix -@*/ Complete(FdAdcHandle* h);
bool /*@ prefix -@*/ Wait(FdAdcHandle* h, uint32_t maxPolls);
bool /*@ prefix -@*/ Read(FdAdcHandle* h, unsigned index, float* volts);
//@% if device.platform == "host"
bool /*@ prefix -@*/ Input(FdAdcHandle* h, unsigned index, uint16_t code);
//@% endif
//@% endfor
#ifdef __cplusplus
}
#endif
//@% from "Gen/Api.j2" import EmitApi, EmitMethod
//@% call(mode, inst) EmitApi("FdAdc", "Adc", Adc.instances)
/*@ EmitMethod(mode, inst, "FdAdc", "Trigger", ret="bool") @*/
/*@ EmitMethod(mode, inst, "FdAdc", "Complete", ret="bool") @*/
/*@ EmitMethod(mode, inst, "FdAdc", "Wait", "uint32_t maxPolls", ret="bool") @*/
/*@ EmitMethod(mode, inst, "FdAdc", "Read", "unsigned index, float* volts", ret="bool") @*/
//@% if device.platform == "host"
/*@ EmitMethod(mode, inst, "FdAdc", "Input", "unsigned index, uint16_t code", ret="bool") @*/
//@% endif
//@% endcall

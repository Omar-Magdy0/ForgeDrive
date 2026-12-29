#pragma once
#include "Drv.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
  uint16_t offset;
  bool active;
  bool enabled;
//@% if device.platform == "host"
  uint16_t counter;
//@% endif
} FdEncoderHandle;
//@% for inst in Encoder.instances
//@% set apiPrefix = "FdEncoder_" ~ inst.name ~ "_"
void /*@ apiPrefix -@*/ Init(FdEncoderHandle* h);
void /*@ apiPrefix -@*/ Deinit(FdEncoderHandle* h);
uint16_t /*@ apiPrefix -@*/ Read(FdEncoderHandle* h);
void /*@ apiPrefix -@*/ Reference(FdEncoderHandle* h, uint16_t position);
bool /*@ apiPrefix -@*/ IndexEvent(FdEncoderHandle* h, bool enable);
//@% if device.platform == "host"
bool /*@ apiPrefix -@*/ Move(FdEncoderHandle* h, int32_t steps);
bool /*@ apiPrefix -@*/ Index(FdEncoderHandle* h);
//@% endif
//@% if inst.index
void /*@ apiPrefix -@*/ OnIndex(uint16_t position);
//@% endif
extern FdEncoderHandle /*@ inst.name @*/;
//@% endfor
#ifdef __cplusplus
}
#endif
//@% from "Gen/Api.j2" import EmitApi, EmitMethod
//@% call(mode, inst) EmitApi("FdEncoder", "Encoder", Encoder.instances)
/*@ EmitMethod(mode, inst, "FdEncoder", "Init", "", ret="void") @*/
/*@ EmitMethod(mode, inst, "FdEncoder", "Deinit", "", ret="void") @*/
/*@ EmitMethod(mode, inst, "FdEncoder", "Read", "", ret="uint16_t") @*/
/*@ EmitMethod(mode, inst, "FdEncoder", "Reference", "uint16_t position", ret="void") @*/
/*@ EmitMethod(mode, inst, "FdEncoder", "IndexEvent", "bool enable", ret="bool") @*/
//@% if device.platform == "host"
/*@ EmitMethod(mode, inst, "FdEncoder", "Move", "int32_t steps", ret="bool") @*/
/*@ EmitMethod(mode, inst, "FdEncoder", "Index", "", ret="bool") @*/
//@% endif
//@% endcall

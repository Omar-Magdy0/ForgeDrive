#pragma once
#include "Drv.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
  uint8_t previous;
  bool enabled;
//@% if device.platform == "host"
  uint8_t state;
//@% endif
} FdHallHandle;
//@% for inst in Hall.instances
//@% set apiPrefix = "FdHall_" ~ inst.name ~ "_"
void /*@ apiPrefix -@*/ Init(FdHallHandle* h);
void /*@ apiPrefix -@*/ Deinit(FdHallHandle* h);
uint8_t /*@ apiPrefix -@*/ Read(FdHallHandle* h);
void /*@ apiPrefix -@*/ ChangeEvent(FdHallHandle* h, bool enable);
//@% if device.platform == "host"
bool /*@ apiPrefix -@*/ Input(FdHallHandle* h, uint8_t state);
//@% endif
void /*@ apiPrefix -@*/ OnChange(uint8_t previous, uint8_t current);
extern FdHallHandle /*@ inst.name @*/;
//@% endfor
#ifdef __cplusplus
}
#endif
//@% from "Gen/Api.j2" import EmitApi, EmitMethod
//@% call(mode, inst) EmitApi("FdHall", "Hall", Hall.instances)
/*@ EmitMethod(mode, inst, "FdHall", "Init", "", ret="void") @*/
/*@ EmitMethod(mode, inst, "FdHall", "Deinit", "", ret="void") @*/
/*@ EmitMethod(mode, inst, "FdHall", "Read", "", ret="uint8_t") @*/
/*@ EmitMethod(mode, inst, "FdHall", "ChangeEvent", "bool enable", ret="void") @*/
//@% if device.platform == "host"
/*@ EmitMethod(mode, inst, "FdHall", "Input", "uint8_t state", ret="bool") @*/
//@% endif
//@% endcall

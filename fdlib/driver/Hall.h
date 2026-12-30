#pragma once
#include "Drv.h"
#ifdef __cplusplus
extern "C" {
#endif
#define FdHall_UnknownInterval UINT32_MAX
#define FdHall_MaxDelayUs 65534U
typedef struct {
  uint8_t previous;
  bool enabled;
  bool captured;
  uint16_t delayUs;
//@% if device.platform == "host"
  uint8_t state;
  uint64_t lastNs;
//@% if Hall.instances | selectattr("filterNs") | list
  uint64_t qualification;
//@% endif
  uint64_t interval;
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
bool /*@ apiPrefix -@*/ SetDelay(FdHallHandle* h, uint32_t delayUs);
void /*@ apiPrefix -@*/ OnChange(uint8_t previous, uint8_t current, uint32_t elapsedUs);
void /*@ apiPrefix -@*/ OnCommutation(void);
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
/*@ EmitMethod(mode, inst, "FdHall", "SetDelay", "uint32_t delayUs", ret="bool") @*/
//@% if device.platform == "host"
/*@ EmitMethod(mode, inst, "FdHall", "Input", "uint8_t state", ret="bool") @*/
//@% endif
//@% endcall

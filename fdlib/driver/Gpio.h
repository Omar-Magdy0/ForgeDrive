#pragma once
#include "Drv.h"
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
  bool active;
//@% if device.platform == "host"
  bool level;
  bool enabled;
//@% endif
} FdGpioHandle;
//@% for inst in Gpio.instances
//@% set prefix = "FdGpio_" ~ inst.name ~ "_"
extern FdGpioHandle /*@ inst.name @*/;
void /*@ prefix -@*/ Init(FdGpioHandle* h);
void /*@ prefix -@*/ Deinit(FdGpioHandle* h);
bool /*@ prefix -@*/ Read(FdGpioHandle* h);
bool /*@ prefix -@*/ Write(FdGpioHandle* h, bool high);
bool /*@ prefix -@*/ Set(FdGpioHandle* h);
bool /*@ prefix -@*/ Clear(FdGpioHandle* h);
bool /*@ prefix -@*/ Toggle(FdGpioHandle* h);
bool /*@ prefix -@*/ ChangeEvent(FdGpioHandle* h, bool enable);
//@% if device.platform == "host"
bool /*@ prefix -@*/ Input(FdGpioHandle* h, bool high);
//@% endif
//@% if inst.trigger != "none"
void /*@ prefix -@*/ OnChange(void);
//@% endif
//@% endfor
#ifdef __cplusplus
}
#endif
//@% from "Gen/Api.j2" import EmitApi, EmitMethod
//@% call(mode, inst) EmitApi("FdGpio", "Gpio", Gpio.instances)
/*@ EmitMethod(mode, inst, "FdGpio", "Init") @*/
/*@ EmitMethod(mode, inst, "FdGpio", "Deinit") @*/
/*@ EmitMethod(mode, inst, "FdGpio", "Read", ret="bool") @*/
/*@ EmitMethod(mode, inst, "FdGpio", "Write", "bool high", ret="bool") @*/
/*@ EmitMethod(mode, inst, "FdGpio", "Set", ret="bool") @*/
/*@ EmitMethod(mode, inst, "FdGpio", "Clear", ret="bool") @*/
/*@ EmitMethod(mode, inst, "FdGpio", "Toggle", ret="bool") @*/
/*@ EmitMethod(mode, inst, "FdGpio", "ChangeEvent", "bool enable", ret="bool") @*/
//@% if device.platform == "host"
/*@ EmitMethod(mode, inst, "FdGpio", "Input", "bool high", ret="bool") @*/
//@% endif
//@% endcall

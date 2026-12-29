#include "Gpio.h"
//@% from "Gen/Input.j2" import UpdateInput
//@% for inst in Gpio.instances
//@% set prefix = "FdGpio_" ~ inst.name ~ "_"
//@% set initial = "true" if inst.initial else "false"
FdGpioHandle /*@ inst.name @*/ = {false, /*@ initial @*/, false};

void /*@ prefix -@*/ Init(FdGpioHandle* h) {
  Fd::AtomicGuard guard;
  h->active = true;
  h->enabled = /*@ "true" if inst.trigger != "none" else "false" @*/;
//@% if inst.mode != "IN"
  h->level = /*@ initial @*/;
//@% endif
}

void /*@ prefix -@*/ Deinit(FdGpioHandle* h) {
  Fd::AtomicGuard guard;
  h->active = false;
  h->enabled = false;
//@% if inst.mode != "IN"
  h->level = /*@ initial @*/;
//@% endif
}

bool /*@ prefix -@*/ Read(FdGpioHandle* h) {
  Fd::AtomicGuard guard;
  return h->level;
}

bool /*@ prefix -@*/ Write(FdGpioHandle* h, bool high) {
//@% if inst.mode == "IN"
  (void)h;
  (void)high;
  return false;
//@% else
  Fd::AtomicGuard guard;
  h->level = high;
  return true;
//@% endif
}

bool /*@ prefix -@*/ Set(FdGpioHandle* h) { return /*@ prefix -@*/ Write(h, true); }
bool /*@ prefix -@*/ Clear(FdGpioHandle* h) { return /*@ prefix -@*/ Write(h, false); }

bool /*@ prefix -@*/ Toggle(FdGpioHandle* h) {
//@% if inst.mode == "IN"
  (void)h;
  return false;
//@% else
  Fd::AtomicGuard guard;
  h->level = !h->level;
  return true;
//@% endif
}

bool /*@ prefix -@*/ ChangeEvent(FdGpioHandle* h, bool enable) {
//@% if inst.trigger == "none"
  (void)h;
  (void)enable;
  return false;
//@% else
  Fd::AtomicGuard guard;
  if (!h->active) return false;
  h->enabled = enable;
  return true;
//@% endif
}

bool /*@ prefix -@*/ Input(FdGpioHandle* h, bool high) {
//@% if inst.mode != "IN"
  (void)h;
  (void)high;
  return false;
//@% else
//@% if inst.trigger == "none"
/*@ UpdateInput("level", "high") | trim | indent(2, true) @*/
//@% else
//@% call UpdateInput("level", "high")
//@% if inst.trigger == "rising"
  if (high) /*@ prefix -@*/ OnChange();
//@% elif inst.trigger == "falling"
  if (!high) /*@ prefix -@*/ OnChange();
//@% else
  /*@ prefix -@*/ OnChange();
//@% endif
//@% endcall
//@% endif
  return true;
//@% endif
}
//@% endfor

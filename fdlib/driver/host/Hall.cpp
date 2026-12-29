#include "Hall.h"
//@% from "Gen/Input.j2" import UpdateInput
//@% for inst in Hall.instances
//@% set prefix = "FdHall_" ~ inst.name ~ "_"
FdHallHandle /*@ inst.name @*/;

uint8_t /*@ prefix -@*/ Read(FdHallHandle* h) {
  Fd::AtomicGuard guard;
  return h->state;
}

void /*@ prefix -@*/ ChangeEvent(FdHallHandle* h, bool enable) {
  Fd::AtomicGuard guard;
  h->enabled = enable;
}

void /*@ prefix -@*/ Init(FdHallHandle* h) {
  /*@ prefix -@*/ ChangeEvent(h, true);
}

void /*@ prefix -@*/ Deinit(FdHallHandle* h) {
  /*@ prefix -@*/ ChangeEvent(h, false);
}

bool /*@ prefix -@*/ Input(FdHallHandle* h, uint8_t state) {
  if (state > 7) return false;
//@% call UpdateInput("state", "state")
  /*@ prefix -@*/ OnChange(previous, state);
//@% endcall
  return true;
}
//@% endfor

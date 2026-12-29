#include "Hall.h"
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
  Fd::AtomicGuard guard;
  const uint8_t previous = h->state;
  h->state = state;
  if (h->enabled && previous != state) /*@ prefix -@*/ OnChange(previous, state);
  return true;
}
//@% endfor

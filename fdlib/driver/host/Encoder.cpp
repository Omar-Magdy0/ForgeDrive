#include "Encoder.h"
//@% for inst in Encoder.instances
//@% set prefix = "FdEncoder_" ~ inst.name ~ "_"
FdEncoderHandle /*@ inst.name @*/;

void /*@ prefix -@*/ Init(FdEncoderHandle* h) {
  Fd::AtomicGuard guard;
  h->counter = 0;
  h->offset = 0;
  h->active = true;
  h->enabled = /*@ "true" if inst.index else "false" @*/;
}

void /*@ prefix -@*/ Deinit(FdEncoderHandle* h) {
  Fd::AtomicGuard guard;
  h->active = false;
  h->enabled = false;
}

uint16_t /*@ prefix -@*/ Read(FdEncoderHandle* h) {
  Fd::AtomicGuard guard;
  return h->counter + h->offset;
}

void /*@ prefix -@*/ Reference(FdEncoderHandle* h, uint16_t position) {
  Fd::AtomicGuard guard;
  h->offset = position - h->counter;
}

bool /*@ prefix -@*/ Move(FdEncoderHandle* h, int32_t steps) {
  Fd::AtomicGuard guard;
  if (!h->active) return false;
  h->counter += static_cast<uint16_t>(steps);
  return true;
}

bool /*@ prefix -@*/ IndexEvent(FdEncoderHandle* h, bool enable) {
//@% if inst.index
  Fd::AtomicGuard guard;
  if (!h->active) return false;
  h->enabled = enable;
  return true;
//@% else
  (void)h;
  (void)enable;
  return false;
//@% endif
}

bool /*@ prefix -@*/ Index(FdEncoderHandle* h) {
//@% if inst.index
  Fd::AtomicGuard guard;
  if (!h->active) return false;
  if (h->enabled) /*@ prefix -@*/ OnIndex(h->counter + h->offset);
  return true;
//@% else
  (void)h;
  return false;
//@% endif
}
//@% endfor

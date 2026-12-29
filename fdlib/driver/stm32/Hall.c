#include "Hall.h"
#include "stm32/*@ device.family @*/xx.h"
//@% from "Gen/Exti.j2" import Route, ChangeMask, Acknowledge
//@% for inst in Hall.instances
//@% set prefix = "FdHall_" ~ inst.name ~ "_"
FdHallHandle /*@ inst.name @*/;
static const uint32_t /*@ prefix -@*/ Mask = /*@ inst.mask @*/U;

uint8_t /*@ prefix -@*/ Read(FdHallHandle* h) {
  (void)h;
//@% for port in inst.gpio.values() | map(attribute=0) | unique
  const uint32_t /*@ "port" ~ port @*/ = /*@ "GPIO" ~ port @*/->IDR;
//@% endfor
  return /*@% for signal in "abc" %@*/((/*@ "port" ~ inst.gpio[signal][0] @*/ >> /*@ inst.gpio[signal][1] @*/) & 1U) << /*@ 2-loop.index0 @*//*@% if not loop.last %@*/ | /*@% endif %@*//*@% endfor %@*/;
}

void /*@ prefix -@*/ Init(FdHallHandle* h) {
  const FdDrvAtomicState lock = FdDrv_AtomicStart();
  const uint32_t mask = /*@ prefix -@*/ Mask;
/*@ Route(inst, "abc", inst.irq.hall, prefix ~ "Irq") @*/
  h->previous = /*@ prefix -@*/ Read(h);
  h->enabled = true;
  EXTI->IMR |= mask;
  FdDrv_AtomicEnd(lock);
}

void /*@ prefix -@*/ ChangeEvent(FdHallHandle* h, bool enable) {
  const FdDrvAtomicState lock = FdDrv_AtomicStart();
  const uint32_t mask = /*@ prefix -@*/ Mask;
  if (enable != h->enabled) {
    h->enabled = enable;
//@% call ChangeMask("mask", "enable")
    h->previous = /*@ prefix -@*/ Read(h);
//@% endcall
  }
  FdDrv_AtomicEnd(lock);
}

void /*@ prefix -@*/ Deinit(FdHallHandle* h) {
  /*@ prefix -@*/ ChangeEvent(h, false);
}

void /*@ prefix -@*/ Irq(void) {
  FdHallHandle* h = &/*@ inst.name @*/;
/*@ Acknowledge(prefix ~ "Mask") @*/
  const uint8_t previous = h->previous;
  const uint8_t current = /*@ prefix -@*/ Read(h);
  h->previous = current;
  FdDrv_AtomicEnd(lock);
  if (current != previous) /*@ prefix -@*/ OnChange(previous, current);
}
//@% endfor

#include "Gpio.h"
#include "stm32/*@ device.family @*/xx.h"
//@% from "Gen/Exti.j2" import Route
//@% for inst in Gpio.instances
//@% set prefix = "FdGpio_" ~ inst.name ~ "_"
//@% set port = "GPIO" ~ inst.gpio.pin[0]
//@% set mask = "1U << " ~ inst.gpio.pin[1]
FdGpioHandle /*@ inst.name @*/;
static const uint32_t /*@ prefix -@*/ Mask = /*@ mask @*/;

void /*@ prefix -@*/ Init(FdGpioHandle* h) {
//@% if inst.trigger != "none"
  const FdDrvAtomicState lock = FdDrv_AtomicStart();
  const uint32_t mask = /*@ prefix -@*/ Mask;
  /*@ Route(inst, ["pin"], inst.irq.gpio, prefix ~ "Irq", inst.trigger) @*/
  h->active = true;
  EXTI->IMR |= mask;
  FdDrv_AtomicEnd(lock);
//@% elif inst.mode != "IN"
  /*@ prefix -@*/ Write(h, /*@ "true" if inst.initial else "false" @*/);
//@% else
  (void)h;
//@% endif
}

void /*@ prefix -@*/ Deinit(FdGpioHandle* h) {
//@% if inst.trigger != "none"
  const FdDrvAtomicState lock = FdDrv_AtomicStart();
  EXTI->IMR &= ~/*@ prefix -@*/ Mask;
  EXTI->PR = /*@ prefix -@*/ Mask;
  h->active = false;
  FdDrv_AtomicEnd(lock);
//@% else
  /*@ prefix -@*/ Init(h);
//@% endif
}

bool /*@ prefix -@*/ Read(FdGpioHandle* h) {
  (void)h;
  return (/*@ port @*/->IDR & /*@ prefix -@*/ Mask) != 0;
}

bool /*@ prefix -@*/ Write(FdGpioHandle* h, bool high) {
  (void)h;
//@% if inst.mode == "IN"
  (void)high;
  return false;
//@% else
  const uint32_t mask = /*@ prefix -@*/ Mask;
  /*@ port @*/->BSRR = high ? mask : mask << 16;
  return true;
//@% endif
}

bool /*@ prefix -@*/ Set(FdGpioHandle* h) { return /*@ prefix -@*/ Write(h, true); }
bool /*@ prefix -@*/ Clear(FdGpioHandle* h) { return /*@ prefix -@*/ Write(h, false); }

bool /*@ prefix -@*/ Toggle(FdGpioHandle* h) {
  (void)h;
//@% if inst.mode == "IN"
  return false;
//@% else
  const FdDrvAtomicState lock = FdDrv_AtomicStart();
  const uint32_t mask = /*@ prefix -@*/ Mask;
  /*@ port @*/->BSRR = (/*@ port @*/->ODR & mask) ? mask << 16 : mask;
  FdDrv_AtomicEnd(lock);
  return true;
//@% endif
}

bool /*@ prefix -@*/ ChangeEvent(FdGpioHandle* h, bool enable) {
//@% if inst.trigger == "none"
  (void)h;
  (void)enable;
  return false;
//@% else
  const FdDrvAtomicState lock = FdDrv_AtomicStart();
  const uint32_t mask = /*@ prefix -@*/ Mask;
  const bool active = h->active;
  if (active && enable != ((EXTI->IMR & mask) != 0)) {
    EXTI->IMR &= ~mask;
    EXTI->PR = mask;
    if (enable) EXTI->IMR |= mask;
  }
  FdDrv_AtomicEnd(lock);
  return active;
//@% endif
}
//@% if inst.trigger != "none"

void /*@ prefix -@*/ Irq(void) {
  const FdDrvAtomicState lock = FdDrv_AtomicStart();
  const uint32_t pending = EXTI->PR & EXTI->IMR & /*@ prefix -@*/ Mask;
  if (pending) EXTI->PR = pending;
  FdDrv_AtomicEnd(lock);
  if (pending) /*@ prefix -@*/ OnChange();
}
//@% endif
//@% endfor

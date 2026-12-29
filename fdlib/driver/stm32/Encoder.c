#include "Encoder.h"
#include "stm32/*@ device.family @*/xx.h"
//@% from "Gen/Exti.j2" import Route
//@% for inst in Encoder.instances
//@% set prefix = "FdEncoder_" ~ inst.name ~ "_"
//@% set timer = "TIM" ~ inst.tim
FdEncoderHandle /*@ inst.name @*/;
//@% if inst.index
static const uint32_t /*@ prefix -@*/ Mask = /*@ inst.mask @*/U;
//@% endif

void /*@ prefix -@*/ Init(FdEncoderHandle* h) {
  __FDGEN__CLK_EN(/*@ timer @*/)
  const FdDrvAtomicState lock = FdDrv_AtomicStart();
  TIM_TypeDef* const tim = /*@ timer @*/;
  tim->CR1 = 0;
  tim->DIER = 0;
  tim->CCER = 0;
  tim->SMCR = 0;
  tim->PSC = 0;
  tim->ARR = UINT16_MAX;
  tim->CCMR1 = TIM_CCMR1_CC1S_0 | TIM_CCMR1_CC2S_0 | (/*@ inst.filter @*/U << 4) | (/*@ inst.filter @*/U << 12);
  tim->CCER = TIM_CCER_CC1E | TIM_CCER_CC2E/*@% if inst.inverted %@*/ | TIM_CCER_CC1P/*@% endif %@*/;
  tim->SMCR = TIM_SMCR_SMS_0 | TIM_SMCR_SMS_1;
  tim->EGR = TIM_EGR_UG;
  tim->SR = 0;
  tim->CNT = 0;
  h->offset = 0;
  h->active = true;
  tim->CR1 = TIM_CR1_CEN;
//@% if inst.index
  const uint32_t mask = /*@ prefix -@*/ Mask;
  /*@ Route(inst, "z", inst.irq.index, prefix ~ "Irq", "rising") @*/
  h->enabled = true;
  EXTI->IMR |= mask;
//@% endif
  FdDrv_AtomicEnd(lock);
}

void /*@ prefix -@*/ Deinit(FdEncoderHandle* h) {
  const FdDrvAtomicState lock = FdDrv_AtomicStart();
  /*@ prefix -@*/ IndexEvent(h, false);
  /*@ timer @*/->CR1 = 0;
  h->active = false;
  FdDrv_AtomicEnd(lock);
}

uint16_t /*@ prefix -@*/ Read(FdEncoderHandle* h) {
  const FdDrvAtomicState lock = FdDrv_AtomicStart();
  const uint16_t position = /*@ timer @*/->CNT + h->offset;
  FdDrv_AtomicEnd(lock);
  return position;
}

void /*@ prefix -@*/ Reference(FdEncoderHandle* h, uint16_t position) {
  const FdDrvAtomicState lock = FdDrv_AtomicStart();
  h->offset = position - /*@ timer @*/->CNT;
  FdDrv_AtomicEnd(lock);
}

bool /*@ prefix -@*/ IndexEvent(FdEncoderHandle* h, bool enable) {
//@% if inst.index
  const FdDrvAtomicState lock = FdDrv_AtomicStart();
  const uint32_t mask = /*@ prefix -@*/ Mask;
  const bool active = h->active;
  if (active && enable != h->enabled) {
    EXTI->IMR &= ~mask;
    EXTI->PR = mask;
    h->enabled = enable;
    if (enable) EXTI->IMR |= mask;
  }
  FdDrv_AtomicEnd(lock);
  return active;
//@% else
  (void)h;
  (void)enable;
  return false;
//@% endif
}
//@% if inst.index

void /*@ prefix -@*/ Irq(void) {
  const FdDrvAtomicState lock = FdDrv_AtomicStart();
  const uint32_t pending = EXTI->PR & EXTI->IMR & /*@ prefix -@*/ Mask;
  if (!pending) {
    FdDrv_AtomicEnd(lock);
    return;
  }
  EXTI->PR = pending;
  const uint16_t position = /*@ timer @*/->CNT + /*@ inst.name @*/.offset;
  FdDrv_AtomicEnd(lock);
  /*@ prefix -@*/ OnIndex(position);
}
//@% endif
//@% endfor

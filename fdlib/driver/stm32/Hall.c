#include "Hall.h"
#include "stm32/*@ device.family @*/xx.h"
#include "System.h"
#include "DrvAtomic.h"
//@% for inst in Hall.instances
//@% set prefix = "FdHall_" ~ inst.name ~ "_"
FdHallHandle /*@ inst.name @*/;
//@% set timer = "TIM" ~ inst.tim
static TIM_TypeDef* const /*@ prefix -@*/ Timer = /*@ timer @*/;
__attribute__((weak)) void /*@ prefix -@*/ OnCommutation(void) {}

uint8_t /*@ prefix -@*/ Read(FdHallHandle* h) {
  (void)h;
//@% for port in inst.gpio.values() | map(attribute=0) | unique
  const uint32_t /*@ "port" ~ port @*/ = /*@ "GPIO" ~ port @*/->IDR;
//@% endfor
  return /*@% for signal in "abc" %@*/((/*@ "port" ~ inst.gpio[signal][0] @*/ >> /*@ inst.gpio[signal][1] @*/) & 1U) << /*@ 2-loop.index0 @*//*@% if not loop.last %@*/ | /*@% endif %@*//*@% endfor %@*/;
}

bool /*@ prefix -@*/ SetDelay(FdHallHandle* h, uint32_t delayUs) {
  if (delayUs > FdHall_MaxDelayUs) return false;
  const FdDrvAtomicState lock = FdDrv_AtomicStart();
  h->delayUs = delayUs;
  /*@ prefix -@*/ Timer->CCR2 = delayUs;
  FdDrv_AtomicEnd(lock);
  return true;
}

void /*@ prefix -@*/ ChangeEvent(FdHallHandle* h, bool enable) {
  TIM_TypeDef* const tim = /*@ prefix -@*/ Timer;
  const FdDrvAtomicState lock = FdDrv_AtomicStart();
  if (enable != h->enabled) {
    tim->DIER = 0;
    tim->CR1 = TIM_CR1_URS;
    tim->CCER = 0;
    h->enabled = enable;
    h->captured = false;
    if (enable) {
      tim->CCR2 = h->delayUs;
      tim->EGR = TIM_EGR_UG;
      tim->SR = 0;
      h->previous = /*@ prefix -@*/ Read(h);
      tim->CCER = TIM_CCER_CC1E;
      tim->DIER = TIM_DIER_CC1IE;
      tim->CR1 |= TIM_CR1_CEN;
    }
  }
  FdDrv_AtomicEnd(lock);
}

void /*@ prefix -@*/ Init(FdHallHandle* h) {
  __FDGEN__CLK_EN(/*@ timer @*/)
  __FDGEN__IRQ_EN(/*@ timer @*/, /*@ inst.irq.hall @*/)
  __FDGEN__IRQ_BIND(/*@ timer @*/, /*@ prefix -@*/ Irq)
  TIM_TypeDef* const tim = /*@ prefix -@*/ Timer;
  const FdDrvAtomicState lock = FdDrv_AtomicStart();
  /*@ prefix -@*/ ChangeEvent(h, false);
  const uint32_t hz = PeriphBusClk(tim);
  if (!hz || hz % 1000000U || hz / 1000000U > 65536U
//@% if inst.icFilter
      || hz != 84000000U
//@% endif
  ) {
    FdDrv_AtomicEnd(lock);
    Error_Handler();
    return;
  }
  tim->CR1 = TIM_CR1_URS;
  tim->CR2 = TIM_CR2_TI1S;
  tim->CCER = 0;
  tim->PSC = hz / 1000000U - 1U;
  tim->ARR = 65535U;
  // TRC captures the same filtered edge that resets CNT and loads the next compare.
  tim->CCMR1 = TIM_CCMR1_CC1S | (/*@ inst.icFilter @*/U << 4) | TIM_CCMR1_OC2PE | TIM_CCMR1_OC2M;
  tim->SMCR = TIM_SMCR_TS_2 | TIM_SMCR_SMS_2;
  h->delayUs = 0;
  /*@ prefix -@*/ ChangeEvent(h, true);
  FdDrv_AtomicEnd(lock);
}

void /*@ prefix -@*/ Deinit(FdHallHandle* h) {
  /*@ prefix -@*/ ChangeEvent(h, false);
}

void /*@ prefix -@*/ Irq(void) {
  FdHallHandle* const h = &/*@ inst.name @*/;
  TIM_TypeDef* const tim = /*@ prefix -@*/ Timer;
  const FdDrvAtomicState lock = FdDrv_AtomicStart();
  const uint32_t flags = tim->SR;
  if (!h->enabled) {
    FdDrv_AtomicEnd(lock);
    return;
  }
  if (flags & TIM_SR_CC1IF) {
    const uint32_t capture = tim->CCR1;
    const uint32_t elapsed = h->captured && !(flags & (TIM_SR_UIF | TIM_SR_CC1OF))
                                 ? capture : FdHall_UnknownInterval;
    // Discard a stale compare only while the new deadline is still ahead.
    // Preserve a match already reached during interrupt latency.
    tim->SR = ~(TIM_SR_UIF | TIM_SR_CC1OF);
    if (!h->delayUs || tim->CNT < h->delayUs) tim->SR = ~TIM_SR_CC2IF;
    tim->DIER = TIM_DIER_CC1IE | (h->delayUs ? TIM_DIER_CC2IE : 0U);
    const uint8_t previous = h->previous;
    h->previous = /*@ prefix -@*/ Read(h);
    h->captured = true;
    const uint8_t current = h->previous;
    FdDrv_AtomicEnd(lock);
    /*@ prefix -@*/ OnChange(previous, current, elapsed);
  } else if ((flags & TIM_SR_CC2IF) && (tim->DIER & TIM_DIER_CC2IE)) {
    tim->DIER = TIM_DIER_CC1IE;
    tim->SR = ~TIM_SR_CC2IF;
    FdDrv_AtomicEnd(lock);
    if (!(flags & TIM_SR_UIF)) /*@ prefix -@*/ OnCommutation();
  } else {
    FdDrv_AtomicEnd(lock);
  }
}
//@% endfor

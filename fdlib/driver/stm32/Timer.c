#include "Timer.h"
#include "stm32/*@ device.family @*/xx_ll_tim.h"
#include "stm32/*@ device.family @*/xx_ll_gpio.h"
#include "System.h"
#include "DrvAtomic.h"

static uint32_t TimerReload(TIM_TypeDef* tim, uint32_t freq, uint32_t divisor, uint32_t* reload) {
  if (freq == 0U) return FdTimer_InvalidArgument;
  const uint32_t ticks = PeriphBusClk(tim) / divisor / freq;
  // ARR zero blocks the counter. Prescaler zero gives one tick per clock.
  if (ticks < 2U || (!IS_TIM_32B_COUNTER_INSTANCE(tim) && ticks > 65536U)) return FdTimer_OutOfRange;
  *reload = ticks - 1U;
  return FdTimer_Ok;
}
//@% for inst in Timer.instances
//@% set apiPrefix = "FdTimer_" ~ inst.name ~ "_"
//@% set timName = "TIM" ~ inst.tim
//@% set irqPrefix = inst.name ~ "_tim" ~ inst.tim ~ "_"
uint32_t /*@ apiPrefix -@*/ Init(FdTimerHandle* h, uint32_t freq) {
  TIM_TypeDef* const tim = /*@ timName @*/;
  uint32_t           arr;
  const uint32_t     result = TimerReload(tim, freq, /*@ inst.prescaler + 1 @*/U, &arr);
  if (result != FdTimer_Ok) return result;
  __FDGEN__CLK_EN(/*@ timName @*/)
  LL_TIM_InitTypeDef timInit = {
      .Prescaler         = /*@ inst.prescaler @*/,
      .CounterMode       = LL_TIM_COUNTERMODE_UP,
      .Autoreload        = arr,
      .ClockDivision     = LL_TIM_CLOCKDIVISION_DIV1,
      .RepetitionCounter = 0};
  LL_TIM_DisableCounter(tim);
  tim->DIER = 0;
  tim->CCER = 0;
  tim->CR1 = 0;
  LL_TIM_EnableARRPreload(tim);
  LL_TIM_SetUpdateSource(tim, LL_TIM_UPDATESOURCE_COUNTER);
  LL_TIM_Init(tim, &timInit);
  LL_TIM_GenerateEvent_UPDATE(tim);
  LL_TIM_ClearFlag_UPDATE(tim);
  //@% for ch in inst.channels
  tim->/*@ "CCMR" ~ ch.ccmr @*/ = (tim->/*@ "CCMR" ~ ch.ccmr @*/ & ~(0xffU << /*@ ch.shift @*/)) |
      (/*@ ch.configuration @*/U << /*@ ch.shift @*/);
  //@% if ch.mode != "capture"
  tim->/*@ "CCR" ~ ch.channel @*/ = 0;
  //@% endif
  tim->CCER |= /*@ (3 if ch.inverted else 1) * ch.enable @*/U;
  //@% endfor
  //@% if inst.advanced
  tim->BDTR |= TIM_BDTR_MOE;
  //@% endif
  tim->SR = ~/*@ 1 + (inst.channels | map(attribute="mask") | sum) @*/U;
  tim->DIER = /*@ (1 if inst["update"] else 0) + (inst.channels | selectattr("event") | map(attribute="mask") | sum) @*/U;
  //@% for vector in inst.vectors
  __FDGEN__IRQ_EN(/*@ vector @*/, /*@ inst.irq["tim"] @*/)
  __FDGEN__IRQ_BIND(/*@ vector @*/, /*@ irqPrefix -@*/ irqhandler)
  //@% endfor
  return 0;
}
uint32_t /*@ apiPrefix -@*/ Frequency(FdTimerHandle* h, uint32_t freq) {
  TIM_TypeDef* const tim = /*@ timName @*/;
  uint32_t           arr;
  const uint32_t     result = TimerReload(tim, freq, /*@ inst.prescaler + 1 @*/U, &arr);
  if (result != FdTimer_Ok) return result;
  const FdDrvAtomicState state = FdDrv_AtomicStart();
  LL_TIM_SetAutoReload(tim, arr);
  LL_TIM_GenerateEvent_UPDATE(tim);
  LL_TIM_ClearFlag_UPDATE(tim);
  FdDrv_AtomicEnd(state);
  return 0;
}
uint32_t /*@ apiPrefix -@*/ Enable(FdTimerHandle* h, bool en) {
  TIM_TypeDef* const tim = /*@ timName @*/;
  if (en) {
    LL_TIM_EnableCounter(tim);
  } else {
    LL_TIM_DisableCounter(tim);
  }
  return 0;
}
FdTimerHandle /*@ inst.name @*/;
uint32_t /*@ apiPrefix -@*/ Counter(FdTimerHandle* h, uint32_t* value) {
  if (!value) return FdTimer_InvalidArgument;
  *value = /*@ timName @*/->CNT;
  return FdTimer_Ok;
}
uint32_t /*@ apiPrefix -@*/ Reload(FdTimerHandle* h, uint32_t* value) {
  if (!value) return FdTimer_InvalidArgument;
  *value = /*@ timName @*/->ARR;
  return FdTimer_Ok;
}
uint32_t /*@ apiPrefix -@*/ SetCounter(FdTimerHandle* h, uint32_t value) {
  if (value > /*@ timName @*/->ARR) return FdTimer_OutOfRange;
  /*@ timName @*/->CNT = value;
  return FdTimer_Ok;
}
static void /*@ irqPrefix -@*/ Event(uint32_t mask, bool en) {
  TIM_TypeDef* const tim = /*@ timName @*/;
  const FdDrvAtomicState state = FdDrv_AtomicStart();
  tim->DIER &= ~mask;
  tim->SR = ~mask;
  if (en) tim->DIER |= mask;
  FdDrv_AtomicEnd(state);
}
uint32_t /*@ apiPrefix -@*/ UpdateEvent(FdTimerHandle* h, bool en) {
  /*@ irqPrefix -@*/ Event(TIM_DIER_UIE, en);
  return FdTimer_Ok;
}
//@% for method in ["Compare", "Capture", "SetCompare", "Channel", "ChannelEvent"]
//@% set arg = "bool en" if method.startswith("Channel") else ("uint32_t value" if method == "SetCompare" else "uint32_t* value")
uint32_t /*@ apiPrefix ~ method @*/(FdTimerHandle* h, unsigned int channel, /*@ arg @*/) {
  //@% if method in ["Compare", "Capture"]
  if (!value) return FdTimer_InvalidArgument;
  //@% endif
  switch (channel) {
    //@% for ch in inst.channels if method.startswith("Channel") or (ch.mode == "capture") == (method == "Capture")
    case /*@ ch.channel @*/: {
      //@% if method == "ChannelEvent"
      /*@ irqPrefix -@*/ Event(/*@ ch.mask @*/U, en);
      //@% elif method == "Channel"
      const FdDrvAtomicState state = FdDrv_AtomicStart();
      if (en) /*@ timName @*/->CCER |= /*@ ch.enable @*/U;
      else /*@ timName @*/->CCER &= ~/*@ ch.enable @*/U;
      /*@ timName @*/->SR = ~/*@ ch.mask @*/U;
      FdDrv_AtomicEnd(state);
      //@% elif method == "SetCompare"
      if (value > /*@ timName @*/->ARR) return FdTimer_OutOfRange;
      /*@ timName @*/->/*@ "CCR" ~ ch.channel @*/ = value;
      //@% else
      *value = /*@ timName @*/->/*@ "CCR" ~ ch.channel @*/;
      //@% endif
      return FdTimer_Ok;
    }
    //@% endfor
    default: return FdTimer_InvalidArgument;
  }
}
//@% endfor
void /*@ irqPrefix -@*/ irqhandler(void) {
  TIM_TypeDef* const tim = /*@ timName @*/;
  const uint32_t pending = tim->SR & tim->DIER & /*@ 1 + (inst.channels | map(attribute="mask") | sum) @*/U;
  if (!pending) return;
  tim->SR = ~pending;
  if (pending & TIM_SR_UIF) /*@ apiPrefix -@*/ OnPeriod();
  //@% for ch in inst.channels
  if ((pending & /*@ ch.mask @*/U) && (tim->CCER & /*@ ch.enable @*/U) && (tim->DIER & /*@ ch.mask @*/U))
    /*@ apiPrefix -@*/ OnChannel(/*@ ch.channel @*/);
  //@% endfor
}
//@% endfor

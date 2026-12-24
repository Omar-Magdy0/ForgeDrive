#include "Timer.h"
#include "stm32/*@ device.family @*/xx_ll_tim.h"
#include "stm32/*@ device.family @*/xx_ll_gpio.h"
#include "System.h"
//TODO: add PWM, CAPTURE , PULSE support, etc in a neat yet simple way
//@% for inst in Timer.instances
//@% set prefix = "FdTimer_" ~ inst.name ~ "_"
//@% set timName = "TIM" ~ inst.tim
//@% set irqPrefix = inst.name ~ "_tim" ~ inst.tim ~ "_"
uint32_t /*@ prefix -@*/ Init(FdTimerHandle* h, uint32_t freq) {
  __FDGEN__CLK_EN(/*@ timName @*/)
  TIM_TypeDef* const tim     = /*@ timName @*/;
  const uint32_t     timClk  = PeriphBusClk(tim);
  LL_TIM_InitTypeDef timInit = {
      .Prescaler         = 0,
      .CounterMode       = LL_TIM_COUNTERMODE_UP,
      .Autoreload        = __LL_TIM_CALC_ARR(timClk, 1, freq),
      .ClockDivision     = LL_TIM_CLOCKDIVISION_DIV1,
      .RepetitionCounter = 0};
  LL_TIM_DisableCounter(tim);
  LL_TIM_EnableARRPreload(tim);
  LL_TIM_SetUpdateSource(tim, LL_TIM_UPDATESOURCE_COUNTER);
  LL_TIM_Init(tim, &timInit);
  LL_TIM_GenerateEvent_UPDATE(tim);
  LL_TIM_ClearFlag_UPDATE(tim);
  //Timer configuration done, lets do the gpio and channels (TODO)
  LL_TIM_EnableIT_UPDATE(TIM1);
  __FDGEN__IRQ_EN(/*@ timName @*/, /*@ inst.irq["tim"] @*/)
  __FDGEN__IRQ_BIND(/*@ timName @*/, /*@ irqPrefix -@*/ irqhandler)
  return 0;
}
uint32_t /*@ prefix -@*/ Frequency(FdTimerHandle* h, uint32_t freq) {
  TIM_TypeDef* const tim    = /*@ timName @*/;
  const uint32_t     timClk = PeriphBusClk(tim);
  const uint32_t     arr    = __LL_TIM_CALC_ARR(timClk, 1U, freq);
  LL_TIM_SetAutoReload(tim, arr);
  LL_TIM_GenerateEvent_UPDATE(tim);
  LL_TIM_ClearFlag_UPDATE(tim);
  return 0;
}
uint32_t /*@ prefix -@*/ Enable(FdTimerHandle* h, bool en) {
  TIM_TypeDef* const tim = /*@ timName @*/;
  if (en) {
    LL_TIM_EnableCounter(tim);
  } else {
    LL_TIM_DisableCounter(tim);
  }
  return 0;
}
FdTimerHandle /*@ inst.name @*/;
void /*@ irqPrefix -@*/ irqhandler() {
  TIM_TypeDef* tim = /*@ timName @*/;
  if (LL_TIM_IsActiveFlag_UPDATE(tim)) {
    LL_TIM_ClearFlag_UPDATE(tim);
    /*@ prefix -@*/ OnPeriod();
  }
  //This should be generated/unrolled based on static time config
  if (LL_TIM_IsActiveFlag_CC1(tim)) {
    /*@ prefix -@*/ OnChannel(1);
  }
  if (LL_TIM_IsActiveFlag_CC2(tim)) {
    /*@ prefix -@*/ OnChannel(2);
  }
  if (LL_TIM_IsActiveFlag_CC3(tim)) {
    /*@ prefix -@*/ OnChannel(3);
  }
  if (LL_TIM_IsActiveFlag_CC4(tim)) {
    /*@ prefix -@*/ OnChannel(4);
  }
}
//@% endfor
#pragma once
#include <stdint.h>
#include "stm32/*@ device.family @*/xx_ll_rcc.h"
#ifdef __cplusplus
extern "C" {
#endif
static inline uint32_t PeriphBusClk(const void* periph) {
  //@% for p in device.periph
  //@% if p.name.startswith("TIM") and p.bus in device.busPscGetter
  if (periph == /*@ p.name @*/) {
    uint32_t clk = /*@ device.busClkGetter[p.bus] @*/ ();
    return (/*@ device.busPscGetter[p.bus][0] @*/ () == /*@ device.busPscGetter[p.bus][1] @*/) ? clk : 2U * clk;
  }
  //@% else
  if (periph == /*@ p.name @*/) return /*@ device.busClkGetter[p.bus] @*/ ();
  //@% endif
  //@% endfor
  return 0U;
}
#define FD_CPU_CLK SystemCoreClock
void SystemDelayUs(uint32_t delay_us);
void Error_Handler(void);
void SystemClock_Config();
void SystemPeriphClock_Init();
void SystemNVIC_Init();
void SystemGPIO_Init();
void FdSystemInitRetainedCrash(void);
#ifdef __cplusplus
}
#endif
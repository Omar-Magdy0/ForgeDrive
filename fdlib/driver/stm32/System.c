#include "System.h"
#include "Drv.h"
#include "stm32/*@ device.family @*/xx_hal.h"
#include "stm32/*@ device.family @*/xx_ll_rcc.h"
#include "stm32/*@ device.family @*/xx_ll_system.h"
#include "stm32/*@ device.family @*/xx_ll_pwr.h"
#include "stm32/*@ device.family @*/xx_ll_utils.h"
#include "stm32/*@ device.family @*/xx_ll_gpio.h"
uint32_t HAL_GetTick(void) {
  return FdDrv_TickMs();
}
void HAL_Delay(uint32_t delay_ms) {
  FdDrv_Delay(delay_ms);
}
void SystemDelayUs(uint32_t delay_us) {
  // Cortex-M4 SUBS and BNE take at least one cycle each. Round up and
  // split long waits so the 32-bit loop counter never wraps.
  uint64_t iterations = ((uint64_t)FD_CPU_CLK * delay_us + 1999999U) / 2000000U;
  while (iterations) {
    uint32_t count = iterations > UINT32_MAX ? UINT32_MAX : (uint32_t)iterations;
    iterations -= count;
    __asm__ volatile("1: subs %0, %0, #1\n\tbne 1b" : "+r"(count) : : "cc", "memory");
  }
}
__attribute__((weak)) void Error_Handler(void) { while (1); }
__attribute__((weak)) void SystemClock_Config() {
  LL_FLASH_SetLatency(LL_FLASH_LATENCY_2);
  while (LL_FLASH_GetLatency() != LL_FLASH_LATENCY_2) {
  }
  LL_PWR_SetRegulVoltageScaling(LL_PWR_REGU_VOLTAGE_SCALE2);
  LL_RCC_HSE_Enable();
  /* Wait till HSE is ready */
  while (LL_RCC_HSE_IsReady() != 1) {
  }
  LL_RCC_HSE_EnableCSS();
  LL_RCC_PLL_ConfigDomain_SYS(LL_RCC_PLLSOURCE_HSE, LL_RCC_PLLM_DIV_25, 336, LL_RCC_PLLP_DIV_4);
  LL_RCC_PLL_ConfigDomain_48M(LL_RCC_PLLSOURCE_HSE, LL_RCC_PLLM_DIV_25, 336, LL_RCC_PLLQ_DIV_7);
  LL_RCC_PLL_Enable();
  /* Wait till PLL is ready */
  while (LL_RCC_PLL_IsReady() != 1) {
  }
  while (LL_PWR_IsActiveFlag_VOS() == 0) {
  }
  LL_RCC_SetAHBPrescaler(LL_RCC_SYSCLK_DIV_1);
  LL_RCC_SetAPB1Prescaler(LL_RCC_APB1_DIV_2);
  LL_RCC_SetAPB2Prescaler(LL_RCC_APB2_DIV_1);
  LL_RCC_SetSysClkSource(LL_RCC_SYS_CLKSOURCE_PLL);
  /* Wait till System clock is ready */
  while (LL_RCC_GetSysClkSource() != LL_RCC_SYS_CLKSOURCE_STATUS_PLL) {
  }
  LL_SetSystemCoreClock(84000000);
  LL_RCC_SetTIMPrescaler(LL_RCC_TIM_PRESCALER_TWICE);
}
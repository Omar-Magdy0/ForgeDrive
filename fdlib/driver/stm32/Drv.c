
#include "Drv.h"
//@% if HasImpl("AdcCommon")
#include "AdcCommon.h"
//@% endif
#include "stm32/*@ device.family @*/xx.h"
#include "stm32/*@ device.family @*/xx_hal.h"
#include "stm32/*@ device.family @*/xx_ll_rcc.h"
#include "System.h"
//@% if HasImpl("Adc")
void FdAdc_Init(void);
//@% endif
FdDrv DRV;
__attribute__((weak)) void FdDrv_OnFatalFault(void) {}
uint64_t FdDrv_GetUid(void) {
#ifdef UID_BASE
  const volatile uint32_t* words = (const volatile uint32_t*)UID_BASE;
  uint64_t hash = UINT64_C(14695981039346656037);
  for (unsigned idx = 0; idx < 3; ++idx) {
    uint32_t word = words[idx];
    for (unsigned byte = 0; byte < 4; ++byte) {
      hash = (hash ^ (word & 0xffu)) * UINT64_C(1099511628211);
      word >>= 8;
    }
  }
  return hash;
#else
  return 0;
#endif
}
void  FdDrv_CCntInit(void) {
#if FDDRV_CCNT_AVAILABLE
  CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
  DWT->CYCCNT       = 0;
  DWT->CTRL        |= DWT_CTRL_CYCCNTENA_Msk;
#endif
}
uint32_t FdDrv_CCnt(void) {
#if FDDRV_CCNT_AVAILABLE
  return DWT->CYCCNT;
#else
  return 0;
#endif
}
uint32_t FdDrv_CCntFreq(void) {
#if FDDRV_CCNT_AVAILABLE
  return FD_CPU_CLK;
#else
  return 0;
#endif
}
FdDrvAtomicState FdDrv_AtomicStart(void) {
  uint32_t primask = __get_PRIMASK();
  __disable_irq();
  return primask;
}
void FdDrv_AtomicEnd(FdDrvAtomicState primask) {
  __set_PRIMASK(primask);
}
void FdDrv_Init(FdDrv* h) {
  FdSystemInitRetainedCrash();
  // The default system clock setup accesses voltage scaling registers.
  __HAL_RCC_PWR_CLK_ENABLE();
  SystemClock_Config();
  __HAL_RCC_SYSCFG_CLK_ENABLE();
  NVIC_SetPriorityGrouping(NVIC_PRIORITYGROUP_4);
  SystemPeriphClock_Init();
  SystemNVIC_Init();
  SystemGPIO_Init();
  if (h) {
//@% if HasImpl("AdcCommon")
    FdAdcCommon_Init(h);
    if (!h->adcRefVlt) return;
//@% if HasImpl("Adc")
    FdAdc_Init();
    // STM32F4 ADC startup time (ADC_STAB_DELAY_US).
    SystemDelayUs(3U);
//@% endif
//@% else
    FdDrv_SetAdcReference(h, 3.3f);
//@% endif
  }
  FdDrv_TickInit();
}

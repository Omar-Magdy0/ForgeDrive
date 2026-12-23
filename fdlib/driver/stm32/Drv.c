


#include "Drv.h"
#include "stm32{{device.family}}xx.h"
#include "stm32{{device.family}}xx_hal.h"
#include "stm32{{device.family}}xx_ll_rcc.h"
#include "System.h"



FdDrv DRV;

void FdDrv_CCntInit(void)
{
    #if FDDRV_CCNT_AVAILABLE
    CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
    DWT->CYCCNT = 0;
    DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;
    #endif
}

uint32_t FdDrv_CCnt(void)
{
    #if FDDRV_CCNT_AVAILABLE
    return DWT->CYCCNT;
    #else 
    return 0;
    #endif
}

uint32_t FdDrv_CCntFreq(void)
{
    return FD_CPU_CLK;
}

uint32_t FdDrv_AtomicStart(void)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    return primask;
}

void FdDrv_AtomicEnd(uint32_t primask)
{
    __set_PRIMASK(primask);
}

#ifdef FDDRV_PERIODIC_MS
void SysTick_Handler(void)
{
    FdDrv_OnMillisecond();
}

bool FdDrv_PeriodicStart(void)
{
    return SysTick_Config(SystemCoreClock / 1000U) == 0U;
}

void FdDrv_PeriodicStop(void)
{
    SysTick->CTRL = 0U;
    SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk;
}
#endif

__attribute__((weak)) void FdDrv_Delay(uint32_t delay_ms)
{
    const uint32_t start = FdDrv_TickMs();
    while ((uint32_t)(FdDrv_TickMs() - start) < delay_ms) {}
}

void FdDrv_Init(FdDrv *h)
{
    // The default system clock setup accesses voltage scaling registers.
    __HAL_RCC_PWR_CLK_ENABLE();
    SystemClock_Config();
    __HAL_RCC_SYSCFG_CLK_ENABLE();
    NVIC_SetPriorityGrouping(NVIC_PRIORITYGROUP_4);
    SystemPeriphClock_Init();
    SystemNVIC_Init();
    SystemGPIO_Init();
    if (h != NULL)
    {
        h->adc2Vlt = (3.3/4095.0);
    }
}
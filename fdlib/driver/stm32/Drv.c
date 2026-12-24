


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

FdDrvAtomicState FdDrv_AtomicStart(void)
{
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    return primask;
}

void FdDrv_AtomicEnd(FdDrvAtomicState primask)
{
    __set_PRIMASK(primask);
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
    FdDrv_TickInit();
}
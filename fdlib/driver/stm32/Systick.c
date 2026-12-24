#include "Drv.h"
#include "stm32{{device.family}}xx.h"

static volatile uint32_t periodMs;

void SysTick_Handler(void)
{
    FdDrv_OnSysTick(periodMs);
}

bool FdDrv_SysTickInit(uint32_t period_ms)
{
    const uint64_t cycles = (uint64_t)SystemCoreClock * period_ms;
    if (!cycles || cycles % 1000U || cycles / 1000U > SysTick_LOAD_RELOAD_Msk + 1U)
        return false;

    FdDrvAtomicState state = FdDrv_AtomicStart();
    if (periodMs || (SysTick->CTRL & SysTick_CTRL_ENABLE_Msk)) {
        FdDrv_AtomicEnd(state);
        return false;
    }
    SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk;
    const bool started = SysTick_Config((uint32_t)(cycles / 1000U)) == 0U;
    if (started) periodMs = period_ms;
    FdDrv_AtomicEnd(state);
    return started;
}

void FdDrv_SysTickDeinit(void)
{
    FdDrvAtomicState state = FdDrv_AtomicStart();
    if (periodMs) {
        SysTick->CTRL = 0U;
        SCB->ICSR = SCB_ICSR_PENDSTCLR_Msk;
        periodMs = 0;
    }
    FdDrv_AtomicEnd(state);
}

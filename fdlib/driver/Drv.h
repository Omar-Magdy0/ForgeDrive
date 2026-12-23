#pragma once

#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C"{
#endif



#define FDDRV_DEVICE_{{device.name | upper}}
#define FDDRV_PLATFORM_{{device.platform | upper}}
#define FDDRV_FAMILY_{{device.family | upper}}
#define FDDRV_DEVICE_CPUCORE_{{device.cpu_core | upper}}
#if defined(DWT) && defined(DWT_CTRL_CYCCNTENA_Msk) && \
    defined(CoreDebug_DEMCR_TRCENA_Msk)
#define FDDRV_CCNT_AVAILABLE 1
#else
#define FDDRV_CCNT_AVAILABLE 0 
#endif

#define __FDGEN__IRQ_BIND(irq_name, handler)
#define __FDGEN__IRQ_EN(irq_name, prio)
#define __FDGEN__CLK_EN(periph)

#define FDDRV_ERR_INVALID_ARG 1
#define FDDRV_ERR_RANGE 2

typedef struct {
    float adc2Vlt;
    float adcRefVlt;
    uint32_t tick_ms;
    bool tickEnabled;
} FdDrv;

extern FdDrv DRV;

typedef uint32_t FdDrvAtomicState;
typedef uint32_t CCnt;

void FdDrv_Init(FdDrv *h);
FdDrvAtomicState FdDrv_AtomicStart(void);
void FdDrv_AtomicEnd(uint32_t FdDrvAtomicState);
void FdDrv_Delay(uint32_t delay_ms);
// One application-owned producer calls IncTick once per elapsed millisecond.
static inline void FdDrv_TickInit(void)
{
    FdDrvAtomicState state = FdDrv_AtomicStart();
    DRV.tick_ms = 0;
    DRV.tickEnabled = true;
    FdDrv_AtomicEnd(state);
}

static inline void FdDrv_TickDeinit(void)
{
    FdDrvAtomicState state = FdDrv_AtomicStart();
    DRV.tickEnabled = false;
    FdDrv_AtomicEnd(state);
}

static inline void FdDrv_IncTick(void)
{
    FdDrvAtomicState state = FdDrv_AtomicStart();
    if (DRV.tickEnabled) ++DRV.tick_ms;
    FdDrv_AtomicEnd(state);
}

static inline uint32_t FdDrv_TickMs(void)
{
    FdDrvAtomicState state = FdDrv_AtomicStart();
    uint32_t ms = DRV.tick_ms;
    FdDrv_AtomicEnd(state);
    return ms;
}

#ifdef FDDRV_PERIODIC_MS
// Optional platform source. The consumer supplies OnMillisecond.
bool FdDrv_PeriodicStart(void);
void FdDrv_PeriodicStop(void);
void FdDrv_OnMillisecond(void);
#endif

void FdDrv_CCntInit(void);
uint32_t FdDrv_CCnt(void);
uint32_t FdDrv_CCntFreq(void);


#ifdef __cplusplus
}
#endif
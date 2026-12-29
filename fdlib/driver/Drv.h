#pragma once
#include "Atomic.h"
#include "DrvAtomic.h"
#include <stdint.h>
#include <stddef.h>
#include <stdbool.h>
#ifdef __cplusplus
extern "C" {
#endif
/*@ "#define FDDRV_DEVICE_" ~ device.name | upper @*/
/*@ "#define FDDRV_PLATFORM_" ~ device.platform | upper @*/
/*@ "#define FDDRV_FAMILY_" ~ device.family | upper @*/
/*@ "#define FDDRV_DEVICE_CPUCORE_" ~ device.cpuCore | upper @*/
// Use the generated target, independent of CMSIS include order.
#if defined(FDDRV_PLATFORM_STM32) && (defined(FDDRV_DEVICE_CPUCORE_CORTEX_M3) || \
                                     defined(FDDRV_DEVICE_CPUCORE_CORTEX_M4) || \
                                     defined(FDDRV_DEVICE_CPUCORE_CORTEX_M7))
#define FDDRV_CCNT_AVAILABLE 1
#else
#define FDDRV_CCNT_AVAILABLE 0
#endif
#define __FDGEN__IRQ_BIND(irq_name, handler)
#define __FDGEN__IRQ_EN(irq_name, prio)
#define __FDGEN__CLK_EN(periph)
#define FDDRV_ERR_INVALID_ARG 1
#define FDDRV_ERR_RANGE       2
#define FDDRV_MAX_DELAY       UINT32_MAX
typedef struct {
  float        adc2Vlt;
  float        adcRefVlt;
  FdAtomicU32  tick_ms;
  FdAtomicBool tickEnabled;
} FdDrv;
extern FdDrv     DRV;
static inline void FdDrv_SetAdcReference(FdDrv* h, float volts) {
  h->adcRefVlt = volts;
  h->adc2Vlt   = volts / 4095.0f;
}
static inline float FdDrv_AdcVolts(uint16_t code) { return code * DRV.adc2Vlt; }
typedef uint32_t CCnt;
void             FdDrv_Init(FdDrv* h);
// Read the instance identifier without initialization. Zero means unavailable.
uint64_t         FdDrv_GetUid(void);
// Start the producer after initialization and stop it before deinitialization.
static inline void FdDrv_TickInit(void) {
  FdAtomicU32_Store(&DRV.tick_ms, 0);
  FdAtomicBool_Store(&DRV.tickEnabled, true);
}
static inline void FdDrv_TickDeinit(void) { FdAtomicBool_Store(&DRV.tickEnabled, false); }
static inline void FdDrv_IncTick(uint32_t elapsed_ms) {
  if (FdAtomicBool_Load(&DRV.tickEnabled)) FdAtomicU32_FetchAdd(&DRV.tick_ms, elapsed_ms);
}
static inline uint32_t FdDrv_TickMs(void) { return FdAtomicU32_Load(&DRV.tick_ms); }
// The tick producer must remain runnable throughout this wait.
static inline void FdDrv_Delay(uint32_t delay_ms) {
  if (!delay_ms) return;
  // Allow for a partial first millisecond without overflowing the wait.
  if (delay_ms < FDDRV_MAX_DELAY) ++delay_ms;
  uint32_t previous = FdDrv_TickMs();
  for (;;) {
    const uint32_t now     = FdDrv_TickMs();
    const uint32_t elapsed = now - previous;
    if (elapsed >= delay_ms) return;
    delay_ms -= elapsed;
    previous  = now;
  }
}
// Select "Systick" in FDGEN. The consumer defines the event with C linkage.
bool     FdDrv_SysTickInit(uint32_t period_ms);
void     FdDrv_SysTickDeinit(void);
void     FdDrv_OnSysTick(uint32_t elapsed_ms);
void     FdDrv_CCntInit(void);
uint32_t FdDrv_CCnt(void);
uint32_t FdDrv_CCntFreq(void);
#ifdef __cplusplus
}
#endif

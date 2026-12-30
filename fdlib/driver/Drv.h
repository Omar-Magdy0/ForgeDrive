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
typedef enum FdCrashStatus : uint32_t {
  FdCrashStatus_NoRecord = 0,
  FdCrashStatus_Valid,
  FdCrashStatus_Unavailable
} FdCrashStatus;
typedef enum FdCrashKind : uint32_t {
  FdCrashKind_Unknown = 0,
  FdCrashKind_ProcessorFault,
  FdCrashKind_MemoryFault,
  FdCrashKind_InstructionFault,
  FdCrashKind_BusFault,
  FdCrashKind_Nmi,
  FdCrashKind_Watchdog,
  FdCrashKind_ResetRequest
} FdCrashKind;
typedef enum FdResetCause : uint32_t {
  FdResetCause_Unknown = 0,
  FdResetCause_PowerOn,
  FdResetCause_Pin,
  FdResetCause_Brownout,
  FdResetCause_SystemRequest,
  FdResetCause_IndependentWatchdog,
  FdResetCause_WindowWatchdog,
  FdResetCause_ClockLoss,
  FdResetCause_LowPower
} FdResetCause;
typedef enum FdCrashField : uint32_t {
  FdCrashField_None = 0,
  FdCrashField_CommonStatus = 1000,
  FdCrashField_CommonKind = 1002,
  FdCrashField_CommonVersion = 1003,
  FdCrashField_CommonNativeException = 1004,
  FdCrashField_CommonAddressWidth = 1005,
  FdCrashField_CommonNativeResetStatus = 1006,
  FdCrashField_CommonResetCause = 1007,
  FdCrashField_CommonPc = 1008,
  FdCrashField_CommonSp = 1009,
  FdCrashField_CommonFrameAvailable = 1010,
  FdCrashField_CommonFrameExtended = 1011,
  FdCrashField_ArmCfsr = 2000,
  FdCrashField_ArmHfsr = 2001,
  FdCrashField_ArmExcReturn = 2002,
  FdCrashField_ArmMmfar = 2003,
  FdCrashField_ArmBfar = 2004,
  FdCrashField_ArmMmfarValid = 2005,
  FdCrashField_ArmBfarValid = 2006,
  FdCrashField_ArmR0 = 2007,
  FdCrashField_ArmR1 = 2008,
  FdCrashField_ArmR2 = 2009,
  FdCrashField_ArmR3 = 2010,
  FdCrashField_ArmR12 = 2011,
  FdCrashField_ArmLr = 2012,
  FdCrashField_ArmPc = 2013,
  FdCrashField_ArmSp = 2014,
  FdCrashField_ArmXpsr = 2015,
  FdCrashField_ArmNmiSource = 2016,
  FdCrashField_RiscvMcause = 3000,
  FdCrashField_RiscvMstatus = 3001,
  FdCrashField_RiscvMepc = 3002,
  FdCrashField_RiscvMtval = 3003
} FdCrashField;
typedef enum FdCrashValueType {
  FdCrashValueType_None,
  FdCrashValueType_U32,
  FdCrashValueType_U64,
  FdCrashValueType_Bool
} FdCrashValueType;
typedef struct {
  FdCrashValueType type;
  union {
    uint32_t u32;
    uint64_t u64;
    bool boolean;
  };
} FdCrashValue;
extern FdDrv     DRV;
bool FdDrv_GetCrashField(FdCrashField field, FdCrashValue* value);
void FdDrv_ClearCrashInfo(void);
void FdDrv_OnFatalFault(void);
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

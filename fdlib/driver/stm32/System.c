#include "System.h"
#include "Drv.h"
#include "stm32/*@ device.family @*/xx_hal.h"
#include "stm32/*@ device.family @*/xx_ll_rcc.h"
#include "stm32/*@ device.family @*/xx_ll_system.h"
#include "stm32/*@ device.family @*/xx_ll_pwr.h"
#include "stm32/*@ device.family @*/xx_ll_utils.h"
#include "stm32/*@ device.family @*/xx_ll_gpio.h"
#include "stm32/*@ device.family @*/xx.h"
#include <stddef.h>

#define FDCRASH_MAGIC   0x46444352U
#define FDCRASH_VERSION 1U

typedef struct {
  uint32_t cfsr;
  uint32_t hfsr;
  uint32_t mmfar;
  uint32_t bfar;
  uint32_t excReturn;
  uint32_t r0;
  uint32_t r1;
  uint32_t r2;
  uint32_t r3;
  uint32_t r12;
  uint64_t sp;
  uint64_t lr;
  uint64_t pc;
  uint32_t xpsr;
  uint32_t nmiSource;
  bool frameAvailable;
  bool frameExtended;
  bool mmfarValid;
  bool bfarValid;
} FdSystemArmCrashInfo;

typedef struct {
  FdCrashStatus status;
  FdCrashKind kind;
  uint32_t version;
  uint32_t nativeException;
  uint32_t nativeResetStatus;
  FdResetCause resetCause;
  uint32_t addressWidth;
  uint64_t pc;
  uint64_t sp;
  bool frameAvailable;
  bool armDiagnosticsAvailable;
  FdSystemArmCrashInfo arm;
} FdSystemCrashInfo;

typedef struct {
  uint32_t magic;
  uint32_t version;
  uint32_t valid;
  uint32_t sequence;
  FdSystemCrashInfo info;
  uint32_t checksum;
} FdCrashRecord;

FdCrashRecord FdSystemCrashRecord __attribute__((section(".noinit"), used, aligned(4)));

static uint32_t FdSystemEmergencyStack[64] __attribute__((section(".noinit.emergency"), used, aligned(8)));
uint32_t FdSystemFatalActive __attribute__((section(".noinit"), used, aligned(4)));

static uint32_t FdSystemChecksum(const FdCrashRecord* record) {
  uint32_t checksum = 0x9e3779b9U;
  const uint8_t* bytes = (const uint8_t*)record;
  for (uint32_t i = 0; i < (offsetof(FdCrashRecord, checksum) / sizeof(uint32_t)); ++i) {
    // The publication marker changes after the checksum is complete.
    if (i == offsetof(FdCrashRecord, valid) / sizeof(uint32_t)) continue;
    uint32_t word;
    __builtin_memcpy(&word, bytes + i * sizeof(word), sizeof(word));
    checksum ^= word + 0x9e3779b9U + (checksum << 6) + (checksum >> 2);
  }
  return checksum;
}

static bool FdSystemRecordValid(const FdCrashRecord* record) {
  return record && record->magic == FDCRASH_MAGIC && record->version == FDCRASH_VERSION &&
         record->valid == 1U && record->checksum == FdSystemChecksum(record);
}

bool FdDrv_GetCrashField(FdCrashField field, FdCrashValue* value) {
  if (!value) return false;
  value->type = FdCrashValueType_None;
  const bool valid = FdSystemRecordValid(&FdSystemCrashRecord);
  if (field == FdCrashField_CommonStatus) {
    // A recognizable but incomplete or corrupt record requires explicit clearing.
    if (!valid && FdSystemCrashRecord.magic == FDCRASH_MAGIC) return false;
    value->type = FdCrashValueType_U32;
    value->u32 = valid ? FdCrashStatus_Valid : FdCrashStatus_NoRecord;
    return true;
  }
  if (!valid) return false;
  const FdSystemCrashInfo* info = &FdSystemCrashRecord.info;
  switch (field) {
  case FdCrashField_CommonKind: *value = (FdCrashValue){.type = FdCrashValueType_U32, .u32 = info->kind}; return true;
  case FdCrashField_CommonVersion: *value = (FdCrashValue){.type = FdCrashValueType_U32, .u32 = info->version}; return true;
  case FdCrashField_CommonNativeException: *value = (FdCrashValue){.type = FdCrashValueType_U32, .u32 = info->nativeException}; return true;
  case FdCrashField_CommonAddressWidth: *value = (FdCrashValue){.type = FdCrashValueType_U32, .u32 = info->addressWidth}; return true;
  case FdCrashField_CommonNativeResetStatus: *value = (FdCrashValue){.type = FdCrashValueType_U32, .u32 = info->nativeResetStatus}; return true;
  case FdCrashField_CommonResetCause: *value = (FdCrashValue){.type = FdCrashValueType_U32, .u32 = info->resetCause}; return true;
  case FdCrashField_CommonPc: if (!info->frameAvailable) return false; *value = (FdCrashValue){.type = FdCrashValueType_U64, .u64 = info->pc}; return true;
  case FdCrashField_CommonSp: *value = (FdCrashValue){.type = FdCrashValueType_U64, .u64 = info->sp}; return true;
  case FdCrashField_CommonFrameAvailable: *value = (FdCrashValue){.type = FdCrashValueType_Bool, .boolean = info->frameAvailable}; return true;
  case FdCrashField_CommonFrameExtended: if (!info->frameAvailable) return false; *value = (FdCrashValue){.type = FdCrashValueType_Bool, .boolean = info->arm.frameExtended}; return true;
  default: break;
  }
  if (!info->armDiagnosticsAvailable) return false;
  switch (field) {
  case FdCrashField_ArmCfsr: *value = (FdCrashValue){.type = FdCrashValueType_U32, .u32 = info->arm.cfsr}; return true;
  case FdCrashField_ArmHfsr: *value = (FdCrashValue){.type = FdCrashValueType_U32, .u32 = info->arm.hfsr}; return true;
  case FdCrashField_ArmExcReturn: *value = (FdCrashValue){.type = FdCrashValueType_U32, .u32 = info->arm.excReturn}; return true;
  case FdCrashField_ArmMmfar: if (!info->arm.mmfarValid) return false; *value = (FdCrashValue){.type = FdCrashValueType_U32, .u32 = info->arm.mmfar}; return true;
  case FdCrashField_ArmBfar: if (!info->arm.bfarValid) return false; *value = (FdCrashValue){.type = FdCrashValueType_U32, .u32 = info->arm.bfar}; return true;
  case FdCrashField_ArmMmfarValid: *value = (FdCrashValue){.type = FdCrashValueType_Bool, .boolean = info->arm.mmfarValid}; return true;
  case FdCrashField_ArmBfarValid: *value = (FdCrashValue){.type = FdCrashValueType_Bool, .boolean = info->arm.bfarValid}; return true;
  case FdCrashField_ArmR0: if (!info->frameAvailable) return false; *value = (FdCrashValue){.type = FdCrashValueType_U32, .u32 = info->arm.r0}; return true;
  case FdCrashField_ArmR1: if (!info->frameAvailable) return false; *value = (FdCrashValue){.type = FdCrashValueType_U32, .u32 = info->arm.r1}; return true;
  case FdCrashField_ArmR2: if (!info->frameAvailable) return false; *value = (FdCrashValue){.type = FdCrashValueType_U32, .u32 = info->arm.r2}; return true;
  case FdCrashField_ArmR3: if (!info->frameAvailable) return false; *value = (FdCrashValue){.type = FdCrashValueType_U32, .u32 = info->arm.r3}; return true;
  case FdCrashField_ArmR12: if (!info->frameAvailable) return false; *value = (FdCrashValue){.type = FdCrashValueType_U32, .u32 = info->arm.r12}; return true;
  case FdCrashField_ArmLr: if (!info->frameAvailable) return false; *value = (FdCrashValue){.type = FdCrashValueType_U32, .u32 = info->arm.lr}; return true;
  case FdCrashField_ArmPc: if (!info->frameAvailable) return false; *value = (FdCrashValue){.type = FdCrashValueType_U32, .u32 = (uint32_t)info->arm.pc}; return true;
  case FdCrashField_ArmSp: if (!info->frameAvailable) return false; *value = (FdCrashValue){.type = FdCrashValueType_U32, .u32 = (uint32_t)info->arm.sp}; return true;
  case FdCrashField_ArmXpsr: if (!info->frameAvailable) return false; *value = (FdCrashValue){.type = FdCrashValueType_U32, .u32 = info->arm.xpsr}; return true;
  case FdCrashField_ArmNmiSource: *value = (FdCrashValue){.type = FdCrashValueType_U32, .u32 = info->arm.nmiSource}; return true;
  default: return false;
  }
}

void FdDrv_ClearCrashInfo(void) {
  FdSystemCrashRecord.valid = 0;
  __DSB();
  FdSystemCrashRecord.magic = 0;
  __DSB();
  __ISB();
}

void FdSystemInitRetainedCrash(void) {
  SCB->SHCSR |= SCB_SHCSR_USGFAULTENA_Msk | SCB_SHCSR_BUSFAULTENA_Msk | SCB_SHCSR_MEMFAULTENA_Msk;
  FdSystemFatalActive = 0;
  if (!FdSystemRecordValid(&FdSystemCrashRecord)) return;
  const uint32_t nativeResetStatus = RCC->CSR;
  FdResetCause resetCause = FdResetCause_Unknown;
  if (nativeResetStatus & RCC_CSR_LPWRRSTF) resetCause = FdResetCause_LowPower;
  else if (nativeResetStatus & RCC_CSR_WWDGRSTF) resetCause = FdResetCause_WindowWatchdog;
  else if (nativeResetStatus & RCC_CSR_IWDGRSTF) resetCause = FdResetCause_IndependentWatchdog;
  else if (nativeResetStatus & RCC_CSR_SFTRSTF) resetCause = FdResetCause_SystemRequest;
#ifdef RCC_CSR_BORRSTF
  else if (nativeResetStatus & RCC_CSR_BORRSTF) resetCause = FdResetCause_Brownout;
#endif
  else if (nativeResetStatus & RCC_CSR_PORRSTF) resetCause = FdResetCause_PowerOn;
  else if (nativeResetStatus & RCC_CSR_PINRSTF) resetCause = FdResetCause_Pin;
  FdSystemCrashRecord.valid = 0;
  __DSB();
  FdSystemCrashRecord.info.nativeResetStatus = nativeResetStatus;
  FdSystemCrashRecord.info.resetCause = resetCause;
  FdSystemCrashRecord.checksum = FdSystemChecksum(&FdSystemCrashRecord);
  __DSB();
  FdSystemCrashRecord.valid = 1;
  RCC->CSR |= RCC_CSR_RMVF;
  __DSB();
  __ISB();
}

extern const uint8_t _fd_ram_start, _fd_ram_end;

static bool FdSystemFrameAddressValid(uint32_t sp, uint32_t excReturn, uint32_t cfsr) {
  if (cfsr & (SCB_CFSR_MSTKERR_Msk | SCB_CFSR_STKERR_Msk |
              SCB_CFSR_MUNSTKERR_Msk | SCB_CFSR_UNSTKERR_Msk)) return false;
  uint32_t words = 8U;
  switch (excReturn) {
  case EXC_RETURN_HANDLER:
  case EXC_RETURN_THREAD_MSP:
  case EXC_RETURN_THREAD_PSP: break;
#if __FPU_PRESENT == 1
  case EXC_RETURN_HANDLER_FPU:
  case EXC_RETURN_THREAD_MSP_FPU:
  case EXC_RETURN_THREAD_PSP_FPU:
    if (cfsr & (SCB_CFSR_MLSPERR_Msk | SCB_CFSR_LSPERR_Msk)) return false;
    words = 26U;
    break;
#endif
  default: return false;
  }
  const uintptr_t start = (uintptr_t)&_fd_ram_start;
  const uintptr_t end = (uintptr_t)&_fd_ram_end;
  if ((sp & 3U) || sp < start || sp >= end || end - sp < words * sizeof(uint32_t)) return false;
  // The alignment word follows the complete basic or extended frame.
  const volatile uint32_t* frame = (const volatile uint32_t*)(uintptr_t)sp;
  return !(frame[7] & (1U << 9)) || end - sp >= (words + 1U) * sizeof(uint32_t);
}

static void FdSystemCaptureException(FdCrashKind kind, uint32_t nativeException, uint32_t sp, uint32_t excReturn) {
  FdSystemCrashRecord.valid = 0;
  __DSB();
  FdSystemCrashRecord.magic = FDCRASH_MAGIC;
  FdSystemCrashRecord.version = FDCRASH_VERSION;
  FdSystemCrashRecord.sequence = FdSystemCrashRecord.sequence + 1U;
  __builtin_memset(&FdSystemCrashRecord.info, 0, sizeof(FdSystemCrashRecord.info));
  FdSystemCrashRecord.info.status = FdCrashStatus_Valid;
  FdSystemCrashRecord.info.kind = kind;
  FdSystemCrashRecord.info.version = FDCRASH_VERSION;
  FdSystemCrashRecord.info.nativeException = nativeException;
  FdSystemCrashRecord.info.addressWidth = 32U;
  FdSystemCrashRecord.info.nativeResetStatus = RCC->CSR;
  FdSystemCrashRecord.info.resetCause = FdResetCause_Unknown;
  FdSystemCrashRecord.info.sp = sp;
  FdSystemCrashRecord.info.armDiagnosticsAvailable = true;
  FdSystemCrashRecord.info.arm.cfsr = SCB->CFSR;
  FdSystemCrashRecord.info.arm.hfsr = SCB->HFSR;
  FdSystemCrashRecord.info.arm.excReturn = excReturn;
  FdSystemCrashRecord.info.arm.mmfarValid = (SCB->CFSR & SCB_CFSR_MMARVALID_Msk) != 0U;
  FdSystemCrashRecord.info.arm.bfarValid = (SCB->CFSR & SCB_CFSR_BFARVALID_Msk) != 0U;
  FdSystemCrashRecord.info.arm.mmfar = (SCB->CFSR & SCB_CFSR_MMARVALID_Msk) ? SCB->MMFAR : 0U;
  FdSystemCrashRecord.info.arm.bfar = (SCB->CFSR & SCB_CFSR_BFARVALID_Msk) ? SCB->BFAR : 0U;
  FdSystemCrashRecord.info.arm.sp = sp;
  if (kind == FdCrashKind_Nmi) {
    FdSystemCrashRecord.info.arm.nmiSource =
        (RCC->CIR & RCC_CIR_CSSF) ? 1U : 0U;
    RCC->CIR |= RCC_CIR_CSSC;
  }

  const bool extended = (excReturn & 0x10U) == 0U;
  if (FdSystemFrameAddressValid(sp, excReturn, FdSystemCrashRecord.info.arm.cfsr)) {
    const volatile uint32_t* frame = (const volatile uint32_t*)sp;
    FdSystemCrashRecord.info.frameAvailable = true;
    FdSystemCrashRecord.info.arm.frameAvailable = true;
    FdSystemCrashRecord.info.arm.frameExtended = extended;
    FdSystemCrashRecord.info.arm.r0 = frame[0];
    FdSystemCrashRecord.info.arm.r1 = frame[1];
    FdSystemCrashRecord.info.arm.r2 = frame[2];
    FdSystemCrashRecord.info.arm.r3 = frame[3];
    FdSystemCrashRecord.info.arm.r12 = frame[4];
    FdSystemCrashRecord.info.arm.lr = frame[5];
    FdSystemCrashRecord.info.arm.pc = frame[6];
    FdSystemCrashRecord.info.arm.xpsr = frame[7];
    FdSystemCrashRecord.info.pc = frame[6];
  }

  __DSB();
  FdSystemCrashRecord.checksum = FdSystemChecksum(&FdSystemCrashRecord);
  __DSB();
  FdSystemCrashRecord.valid = 1U;
  __DSB();
  __ISB();
}

void FdSystemFatalException(FdCrashKind kind, uint32_t sp, uint32_t excReturn, bool shutdownDone) {
  FdSystemFatalActive = 1;
  if (!shutdownDone) FdDrv_OnFatalFault();
  SCB->SHCSR &= ~(SCB_SHCSR_USGFAULTENA_Msk | SCB_SHCSR_BUSFAULTENA_Msk | SCB_SHCSR_MEMFAULTENA_Msk);
  uint32_t nativeException = 3U;
  if (kind == FdCrashKind_MemoryFault) nativeException = 4U;
  else if (kind == FdCrashKind_BusFault) nativeException = 5U;
  else if (kind == FdCrashKind_InstructionFault) nativeException = 6U;
  else if (kind == FdCrashKind_Nmi) nativeException = 2U;
  FdSystemCaptureException(kind, nativeException, sp, excReturn);
  __DSB();
  __ISB();
  NVIC_SystemReset();
  for (;;) {}
}

__attribute__((naked, used)) void HardFault_Handler(void) {
  __asm volatile(
    "ldr r3, =FdSystemFatalActive\n"
    "movs r0, #1\n"
    "str r0, [r3]\n"
    "movs r0, #1\n"
    "mrs r1, msp\n"
    "tst lr, #4\n"
    "it ne\n"
    "mrsne r1, psp\n"
    "mov r2, lr\n"
    "ldr r3, =FdSystemEmergencyStack\n"
    "add r3, r3, #256\n"
    "msr msp, r3\n"
    "isb\n"
    "movs r3, #0\n"
    "b FdSystemFatalException\n");
}
__attribute__((naked, used)) void MemManage_Handler(void) {
  __asm volatile(
    "ldr r3, =FdSystemFatalActive\n"
    "movs r0, #1\n"
    "str r0, [r3]\n"
    "movs r0, #2\n"
    "mrs r1, msp\n"
    "tst lr, #4\n"
    "it ne\n"
    "mrsne r1, psp\n"
    "mov r2, lr\n"
    "ldr r3, =FdSystemEmergencyStack\n"
    "add r3, r3, #256\n"
    "msr msp, r3\n"
    "isb\n"
    "movs r3, #0\n"
    "b FdSystemFatalException\n");
}
__attribute__((naked, used)) void BusFault_Handler(void) {
  __asm volatile(
    "ldr r3, =FdSystemFatalActive\n"
    "movs r0, #1\n"
    "str r0, [r3]\n"
    "movs r0, #4\n"
    "mrs r1, msp\n"
    "tst lr, #4\n"
    "it ne\n"
    "mrsne r1, psp\n"
    "mov r2, lr\n"
    "ldr r3, =FdSystemEmergencyStack\n"
    "add r3, r3, #256\n"
    "msr msp, r3\n"
    "isb\n"
    "movs r3, #0\n"
    "b FdSystemFatalException\n");
}
__attribute__((naked, used)) void UsageFault_Handler(void) {
  __asm volatile(
    "ldr r3, =FdSystemFatalActive\n"
    "movs r0, #1\n"
    "str r0, [r3]\n"
    "movs r0, #3\n"
    "mrs r1, msp\n"
    "tst lr, #4\n"
    "it ne\n"
    "mrsne r1, psp\n"
    "mov r2, lr\n"
    "ldr r3, =FdSystemEmergencyStack\n"
    "add r3, r3, #256\n"
    "msr msp, r3\n"
    "isb\n"
    "movs r3, #0\n"
    "b FdSystemFatalException\n");
}
__attribute__((naked, used)) void NMI_Handler(void) {
  __asm volatile(
    "ldr r3, =FdSystemFatalActive\n"
    "ldr r0, [r3]\n"
    "cmp r0, #0\n"
    "bne 2f\n"
    "movs r0, #1\n"
    "str r0, [r3]\n"
    "mrs r1, msp\n"
    "tst lr, #4\n"
    "it ne\n"
    "mrsne r1, psp\n"
    "mov r2, lr\n"
    "mov r5, r1\n"
    "mov r6, r2\n"
    "ldr r3, =FdSystemEmergencyStack\n"
    "add r3, r3, #256\n"
    "msr msp, r3\n"
    "isb\n"
    "bl FdDrv_OnFatalFault\n"
    "movs r0, #5\n"
    "mov r1, r5\n"
    "mov r2, r6\n"
    "movs r3, #1\n"
    "b FdSystemFatalException\n"
    "2:\n"
    "bl FdDrv_OnFatalFault\n"
    "ldr r0, =0xe000ed0c\n"
    "ldr r1, =0x05fa0004\n"
    "str r1, [r0]\n"
    "1:\n"
    "b 1b\n");
}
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
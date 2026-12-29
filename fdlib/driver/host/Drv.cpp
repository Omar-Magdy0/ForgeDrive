#include "Drv.h"
//@% if HasImpl("AdcCommon")
#include "AdcCommon.h"
//@% endif
#include <stdint.h>
#include <cstdlib>
#include <mutex>
#include "SilTick.h"
FdDrv DRV;
// Shared across threads, including callers that run before FdDrv_Init.
static std::recursive_mutex& AtomicMutex() {
  static std::recursive_mutex mutex;
  return mutex;
}
FdDrvAtomicState FdDrv_AtomicStart(void) {
  AtomicMutex().lock();
  return 1; // Preserve the host token. The mutex tracks ownership and nesting.
}
void FdDrv_AtomicEnd(FdDrvAtomicState) {
  AtomicMutex().unlock();
}
uint64_t FdDrv_GetUid(void) {
#ifndef FDDRV_UID_ENV
#define FDDRV_UID_ENV "FDDRV_UID"
#endif
  const char* uid = std::getenv(FDDRV_UID_ENV);
  return uid ? std::strtoull(uid, nullptr, 0) : 1;
}
void FdDrv_Init(FdDrv* h) {
  SilTick::Init(SilTick::Mode::INTERNAL);
  if (h) {
//@% if HasImpl("AdcCommon")
    FdAdcCommon_Init(h);
//@% else
    FdDrv_SetAdcReference(h, 3.3f);
//@% endif
  }
  FdDrv_TickInit();
}
__attribute__((weak)) void     FdDrv_CCntInit() {};
__attribute__((weak)) uint32_t FdDrv_CCnt(void) { return 0; };
__attribute__((weak)) uint32_t FdDrv_CCntFreq(void) { return 0; };

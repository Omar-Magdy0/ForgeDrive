#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
// Critical sections used by the core atomic fallback.
typedef uint32_t FdDrvAtomicState;
FdDrvAtomicState FdDrv_AtomicStart(void);
void             FdDrv_AtomicEnd(FdDrvAtomicState state);
#ifdef __cplusplus
}
#endif

#pragma once
#include <stdint.h>

// Driver types used by the standalone host tests.
typedef struct {
  float adc2Vlt;
  float adcRefVlt;
} FdDrv;
typedef uint32_t FdDrvAtomicState;
extern "C" {
FdDrvAtomicState FdDrv_AtomicStart(void);
void FdDrv_AtomicEnd(FdDrvAtomicState state);
}

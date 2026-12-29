#pragma once
#include "Drv.h"
#ifdef __cplusplus
extern "C" {
#endif
// A measured reference must be inside the ADC range and imply a plausible supply.
static inline float FdAdcCommon_Reference(float known, float mean) {
  if (!(mean > 0 && mean < 4095)) return 0;
  const float volts = known * 4095.0f / mean;
  return volts >= 1.7f && volts <= 3.6f ? volts : 0;
}
void FdAdcCommon_Init(FdDrv* h);
#ifdef __cplusplus
}
#endif

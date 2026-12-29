#include "AdcCommon.h"

//@% if AdcCommon.referenceMv
/*@ "#define FDADC_REFERENCE_MV " ~ AdcCommon.referenceMv @*/
//@% endif
#ifndef FDADC_REFERENCE_MV
#define FDADC_REFERENCE_MV 3300
#endif

void FdAdcCommon_Init(FdDrv* h) {
  FdDrv_SetAdcReference(h, FDADC_REFERENCE_MV / 1000.0f);
}

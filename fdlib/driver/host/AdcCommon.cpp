#include "AdcCommon.h"
#include <cstdlib>

//@% if AdcCommon.source == "channel"
/*@ "#define FDADC_INPUT_MV " ~ AdcCommon.inputMv @*/
/*@ "#define FDADC_SUPPLY_MV " ~ AdcCommon.simulatedMv @*/
/*@ "#define FDADC_REFERENCE_MV " ~ AdcCommon.referenceMv @*/
//@% elif AdcCommon.source == "vrefint"
/*@ "#define FDADC_REFERENCE_MV " ~ AdcCommon.simulatedMv @*/
//@% else
/*@ "#define FDADC_REFERENCE_MV " ~ AdcCommon.referenceMv @*/
//@% endif
#ifndef FDADC_REFERENCE_MV
#define FDADC_REFERENCE_MV 3300
#endif

void FdAdcCommon_Init(FdDrv* h) {
#ifdef FDADC_INPUT_MV
  constexpr unsigned supply = FDADC_SUPPLY_MV;
  constexpr unsigned input = FDADC_INPUT_MV;
  constexpr unsigned code = supply ? (input * 4095U + supply / 2U) / supply : 0;
  const float reference = FdAdcCommon_Reference(FDADC_REFERENCE_MV / 1000.0f, code);
#else
  const float reference = FDADC_REFERENCE_MV / 1000.0f;
#endif
  FdDrv_SetAdcReference(h, reference);
  if (!reference) std::abort();
}

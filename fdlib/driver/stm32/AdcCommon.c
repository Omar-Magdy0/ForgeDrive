#include "AdcCommon.h"
#include "System.h"
#include "stm32/*@ device.family @*/xx_ll_adc.h"
#include "stm32/*@ device.family @*/xx_ll_bus.h"

// Preserve the existing startup settling interval for VREFINT and ADC enable.
void FdAdcCommon_Settle(void) {
  for (volatile unsigned delay = 10000; delay; ) --delay;
}

//@% if not AdcCommon.referenceMv
static float MeasureReference(void) {
  const uint16_t factory = *VREFINT_CAL_ADDR;
  if (!factory || factory > 4095) return 0;
  ADC->CCR |= ADC_CCR_TSVREFE;
  LL_ADC_SetChannelSamplingTime(ADC1, LL_ADC_CHANNEL_VREFINT, LL_ADC_SAMPLINGTIME_480CYCLES);
  LL_ADC_REG_SetSequencerRanks(ADC1, LL_ADC_REG_RANK_1, LL_ADC_CHANNEL_VREFINT);
  LL_ADC_Enable(ADC1);
  FdAdcCommon_Settle();
  uint32_t sum = 0;
  for (unsigned i = 0; i <= 30; ++i) {
    LL_ADC_REG_StartConversionSWStart(ADC1);
    unsigned polls = 100000;
    while (!LL_ADC_IsActiveFlag_EOCS(ADC1)) {
      if (!--polls) return 0;
    }
    const uint16_t code = LL_ADC_REG_ReadConversionData12(ADC1);
    if (i) sum += code;
  }
  const uint32_t mean = sum / 30;
  return mean ? (factory * (VREFINT_CAL_VREF / 1000.0f)) / mean : 0;
}
//@% endif

void FdAdcCommon_Init(FdDrv* h) {
  __FDGEN__CLK_EN(ADC1)
  //@% for number in device.adc if number != 1
  __FDGEN__CLK_EN(ADC/*@ number @*/)
  //@% endfor
  LL_ADC_CommonInitTypeDef common = {.CommonClock = LL_ADC_CLOCK_SYNC_PCLK_DIV4};
  LL_ADC_CommonInit(__LL_ADC_COMMON_INSTANCE(ADC1), &common);
  //@% if AdcCommon.referenceMv
  FdDrv_SetAdcReference(h, /*@ AdcCommon.referenceMv @*/ / 1000.0f);
  //@% else
  const float reference = MeasureReference();
  LL_ADC_Disable(ADC1);
  LL_ADC_DeInit(ADC1);
  FdDrv_SetAdcReference(h, reference);
  if (!reference) Error_Handler();
  //@% endif
}

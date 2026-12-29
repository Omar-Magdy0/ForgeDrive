#include "AdcCommon.h"
#include "System.h"
#include "stm32/*@ device.family @*/xx_ll_adc.h"
#include "stm32/*@ device.family @*/xx_ll_bus.h"

//@% if AdcCommon.source in ("vrefint", "channel")
//@% set internal = AdcCommon.source == "vrefint"
//@% set converter = "ADC1" if internal else "ADC" ~ AdcCommon.adc
static float MeasureReference(ADC_TypeDef* adc) {
  //@% if internal
  const uint16_t factory = *VREFINT_CAL_ADDR;
  if (!factory || factory >= 4095) return 0;
  const float known = (VREFINT_CAL_VREF / 1000.0f) * factory / 4095.0f;
  const uint32_t channel = LL_ADC_CHANNEL_VREFINT;
  ADC->CCR |= ADC_CCR_TSVREFE;
  //@% else
  const float known = /*@ AdcCommon.referenceMv @*/ / 1000.0f;
  const uint32_t channel = LL_ADC_CHANNEL_/*@ AdcCommon.channel @*/;
  //@% endif
  LL_ADC_SetChannelSamplingTime(adc, channel, LL_ADC_SAMPLINGTIME_480CYCLES);
  LL_ADC_REG_SetSequencerRanks(adc, LL_ADC_REG_RANK_1, channel);
  LL_ADC_Enable(adc);
  SystemDelayUs(/*@ "LL_ADC_DELAY_VREFINT_STAB_US" if internal else "3U" @*/);
  enum { Samples = /*@ 30 if internal else 8 @*/ };
  uint32_t sum = 0;
  for (unsigned i = 0; i <= Samples; ++i) {
    LL_ADC_REG_StartConversionSWStart(adc);
    unsigned polls = 100000;
    while (!LL_ADC_IsActiveFlag_EOCS(adc)) {
      if (!--polls) return 0;
    }
    const uint16_t code = LL_ADC_REG_ReadConversionData12(adc);
    if (!i) continue;
    if (!code || code >= 4095) return 0;
    sum += code;
  }
  return FdAdcCommon_Reference(known, (float)sum / Samples);
}
//@% endif

void FdAdcCommon_Init(FdDrv* h) {
  __FDGEN__CLK_EN(ADC1)
  //@% for number in device.adc if number != 1
  __FDGEN__CLK_EN(ADC/*@ number @*/)
  //@% endfor
  //@% if AdcCommon.source == "channel" and AdcCommon.adc != 1 and AdcCommon.adc not in device.adc
  __FDGEN__CLK_EN(/*@ converter @*/)
  //@% endif
  LL_ADC_CommonInitTypeDef common = {.CommonClock = LL_ADC_CLOCK_SYNC_PCLK_DIV4};
  LL_ADC_CommonInit(__LL_ADC_COMMON_INSTANCE(ADC1), &common);
  //@% if AdcCommon.source in ("fixed", "vrefPlus")
  FdDrv_SetAdcReference(h, /*@ AdcCommon.referenceMv @*/ / 1000.0f);
  //@% else
  ADC_TypeDef* adc = /*@ converter @*/;
  const float reference = MeasureReference(adc);
  LL_ADC_Disable(adc);
  LL_ADC_DeInit(adc);
  //@% if internal
  ADC->CCR &= ~ADC_CCR_TSVREFE;
  //@% endif
  FdDrv_SetAdcReference(h, reference);
  if (!reference) Error_Handler();
  //@% endif
}

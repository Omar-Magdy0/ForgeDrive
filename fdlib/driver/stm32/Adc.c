#include "Adc.h"
#include "stm32/*@ device.family @*/xx_ll_adc.h"
void FdAdc_Init(void) {
  //@% for inst in Adc.instances
  LL_ADC_DeInit(ADC/*@ inst.adc @*/);
  //@% for ch in inst.channels
  LL_ADC_SetChannelSamplingTime(ADC/*@ inst.adc @*/, LL_ADC_CHANNEL_/*@ ch @*/, LL_ADC_SAMPLINGTIME_480CYCLES);
  //@% endfor
  LL_ADC_Enable(ADC/*@ inst.adc @*/);
  //@% endfor
}

//@% for inst in Adc.instances
//@% set prefix = "FdAdc_" ~ inst.name ~ "_"
static float /*@ prefix -@*/ samples[/*@ prefix -@*/ Count];
FdAdcHandle /*@ inst.name @*/ = {false, false, 0, /*@ prefix -@*/ samples};
static ADC_TypeDef* const /*@ prefix -@*/ adc = ADC/*@ inst.adc @*/;
static const uint32_t /*@ prefix -@*/ channels[] = {
  //@% for ch in inst.channels
  LL_ADC_CHANNEL_/*@ ch @*/,
  //@% endfor
};

static void /*@ prefix -@*/ Start(FdAdcHandle* h) {
  LL_ADC_REG_SetSequencerRanks(/*@ prefix -@*/ adc, LL_ADC_REG_RANK_1, /*@ prefix -@*/ channels[h->index]);
  LL_ADC_REG_StartConversionSWStart(/*@ prefix -@*/ adc);
}

static bool /*@ prefix -@*/ Poll(FdAdcHandle* h, uint16_t* code) {
  (void)h;
  if (!LL_ADC_IsActiveFlag_EOCS(/*@ prefix -@*/ adc)) return false;
  *code = LL_ADC_REG_ReadConversionData12(/*@ prefix -@*/ adc);
  return true;
}
//@% include "Gen/Adc.j2"
//@% endfor

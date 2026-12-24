#include "Mc3p.h"

#define ADC_RES 12

void FdMc3pStatic_ScaleCompute(FdMc3pSync syncIdx, float gain, float offset, int16_t scale[2])
{
    float puScale = 0;
    if(syncIdx >= FdMc3pSync_VsBus && syncIdx <= FdMc3pSync_VsW)
        puScale = FDMC3P_VS_SCALE;
    else if(syncIdx >= FdMc3pSync_CsBus && syncIdx <= FdMc3pSync_CsW)
        puScale = FDMC3P_CS_SCALE;
    else
        return;
    scale[0] = (int16_t)roundf((gain / puScale) * DRV.adc2Vlt * 32768.0f * (1UL << ADC_RES));
    scale[1] = (int16_t)roundf(offset / DRV.adc2Vlt);
}
void FdMc3pHandle_ScaleGet(FdMc3pHandle* h, FdMc3pSync syncIdx, float* gain, float* offset)
{
    float scale = 0;
    if(syncIdx >= FdMc3pSync_VsBus && syncIdx <= FdMc3pSync_VsW)
        scale = FDMC3P_VS_SCALE;
    else if(syncIdx >= FdMc3pSync_CsBus && syncIdx <= FdMc3pSync_CsW)
        scale = FDMC3P_CS_SCALE;
    else
        return;
    *gain   = ((float)h->syncScale[syncIdx][0] * scale) / (DRV.adc2Vlt * 32768.0f * (1UL << ADC_RES));
    *offset = (float)h->syncScale[syncIdx][1] * DRV.adc2Vlt;
}

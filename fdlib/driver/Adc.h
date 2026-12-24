#pragma once
#include <stdint.h>
#include "Drv.h"
uint16_t    FdAdc_SampleSingle(uint32_t channel);
void        FdAdc_Calibrate();
extern bool FdAdc_CommonInitialized;

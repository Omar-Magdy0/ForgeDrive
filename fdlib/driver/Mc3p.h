#pragma once
#include "Drv.h"
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/** @brief Number of synchronized ADC channels for MC3P. */
#define FDMC3P_SYNC_CHANNELS_MAX   7
#define FDMC3P_BG_CHANNELS_MAX     8
#define FDMC3P_VS_SCALE            /*@ Mc3p.vsScl @*/
#define FDMC3P_CS_SCALE            /*@ Mc3p.csScl @*/
#define FDMC3P_ADCRES              /*@ Mc3p.adcRes @*/
#define FDMC3P_SCALE               15
#define MC3P_SATURATE(v, min, max) (((v) > (max)) ? (max) : (((v) < (min)) ? (min) : (v)))
static inline int16_t FdMc3p_SaturateQ15(int32_t value) {
  if (value > INT16_MAX) return INT16_MAX;
  if (value < INT16_MIN) return INT16_MIN;
  return (int16_t)value;
}
#define Q15_HALF       16384 // 0.5 × 32768
#define Q15_SQRT3_BY_2 28378 // 0.8660254 × 32768
#include <stdbool.h>
#include <math.h>
typedef enum {
  FdMc3pCsType_None        = 0,
  FdMc3pCsType_TripleShunt = 1,
  FdMc3pCsType_DoubleShunt = 2,
  FdMc3pCsType_SingleShunt = 3,
  FdMc3pCsType_Inline      = 4
} FdMc3pCsType;
typedef enum {
  FdMc3pSector_Float = 0, /**< Floating state (all MOSFETs OFF) */
  FdMc3pSector_Trap1,     /**< Trapezoidal Sector 1 */
  FdMc3pSector_Trap2,     /**< Trapezoidal Sector 2 */
  FdMc3pSector_Trap3,     /**< Trapezoidal Sector 3 */
  FdMc3pSector_Trap4,     /**< Trapezoidal Sector 4 */
  FdMc3pSector_Trap5,     /**< Trapezoidal Sector 5 */
  FdMc3pSector_Trap6,     /**< Trapezoidal Sector 6 */
  FdMc3pSector_Svm1,      /**< SVM Sector 1 */
  FdMc3pSector_Svm2,      /**< SVM Sector 2 */
  FdMc3pSector_Svm3,      /**< SVM Sector 3 */
  FdMc3pSector_Svm4,      /**< SVM Sector 4 */
  FdMc3pSector_Svm5,      /**< SVM Sector 5 */
  FdMc3pSector_Svm6       /**< SVM Sector 6 */
} FdMc3pSector;
/**
 * @brief Enumeration for motor control modulation modes.
 */
typedef enum { FdMc3pMode_None = 0,
               FdMc3pMode_Trap,
               FdMc3pMode_Svm,
               FdMc3pMode_Calib } FdMc3pMode;
/** @brief Check if sector is within Space Vector Modulation range. */
#define IS_SVM_SECTOR(sector) (sector >= FdMc3pSector_Svm1 && sector <= FdMc3pSector_Svm6)
/** @brief Check if sector is within Trapezoidal range. */
#define IS_TRAP_SECTOR(sector) (sector >= FdMc3pSector_Trap1 && sector <= FdMc3pSector_Trap6)
/**
 * @brief Enumeration for the state of each motor phase.
 */
typedef enum {
  FdMc3pPhaseState_Float = 0, /**< Phase is floating */
  FdMc3pPhaseState_HPwm,      /**< High-side PWM active */
  FdMc3pPhaseState_LPwm,      /**< Low-side PWM active */
  FdMc3pPhaseState_Comp,      /**< Complementary PWM active */
  FdMc3pPhaseState_HOn,       /**< High-side strictly ON */
  FdMc3pPhaseState_LOn        /**< Low-side strictly ON */
} FdMc3pPhaseState;
typedef struct {
  FdMc3pPhaseState phase_state[3]; // A,B,C: COMP, L_ON, FLOAT
} FdMc3pSectorMap;
const FdMc3pSectorMap trap_table[6] = {
  //@% for sector in Mc3p.trapSectors
  [FdMc3pSector_Trap/*@ loop.index @*/ - 1] = { { FdMc3pPhaseState_/*@ sector | join(", FdMc3pPhaseState_") @*/ } },
  //@% endfor
};
/**
 * @brief Mapping for synchronized ADC measurements.
 */
typedef enum {
  FdMc3pSync_VsBus = 0,              /**< DC Bus Voltage */
  FdMc3pSync_VsU,                    /**< Phase U Voltage */
  FdMc3pSync_VsV,                    /**< Phase V Voltage */
  FdMc3pSync_VsW,                    /**< Phase W Voltage */
  FdMc3pSync_CsU,                    /**< Phase U Current */
  FdMc3pSync_CsV,                    /**< Phase V Current */
  FdMc3pSync_CsW,                    /**< Phase W Current */
  FdMc3pSync_CsBus = FdMc3pSync_CsU, /**< DC Bus Current */
} FdMc3pSync;
/**
 * @brief Configuration structure for MC3P PWM and duty limits.
 */
typedef struct {
  uint32_t pwm_hz;      /**< PWM Frequency in Hertz */
  uint32_t deadtime_ns; /**< Deadtime in Nanoseconds */
  float    maxDuty;     /**< Maximum allowable duty cycle */
  float    minDuty;     /**< Minimum allowable duty cycle */
  float    dtcThresh;
  bool     dtcActive;
  bool     offsetCalib;
} FdMc3pConfig;
/**
 * @brief Main handle structure for the MC3P driver instance.
 */
typedef struct {
  FdMc3pConfig          config;
  volatile FdMc3pMode   mode;
  volatile FdMc3pSector sectorLast;
  uint32_t              maxTimer;
  uint16_t              maxDuty;
  uint16_t              minDuty;
  int16_t               dutyU;
  int16_t               dutyV;
  int16_t               dutyW;
  int16_t               syncScale[FDMC3P_SYNC_CHANNELS_MAX][2];
  uint16_t              bgData[FDMC3P_BG_CHANNELS_MAX];
  int16_t               rankScale[4][2];
  int16_t               dtcComp_Q15;
  int16_t               dtcThresh_Q15;
  uint16_t              dtcState;
  bool                  deferOutputs; /**< Hold outputs off until the first active phase command. */
} FdMc3pHandle;
void FdMc3pStatic_EmergencyShutdown(void);
/** @brief Data structure for SVM-specific measurements. */
typedef struct {
  int16_t vBus_Q15;
  int16_t cU_Q15;
  int16_t cV_Q15;
  int16_t cW_Q15;
} FdMc3pSvmData;
/** @brief Data structure for Trapezoidal-specific measurements. */
typedef struct {
  int16_t vBus_Q15;
  int16_t vBemf_Q15;
  int16_t cBus_Q15;
} FdMc3pTrapData;
/* Conversion Macros */
#define FDMC3P_VS2F(vs) (((float)(vs) * FDMC3P_VS_SCALE / (float)(1 << FDMC3P_SCALE)))
#define FDMC3P_CS2F(cs) (((float)(cs) * FDMC3P_CS_SCALE / (float)(1 << FDMC3P_SCALE)))
#define FDMC3P_F2VS(f)  ((int16_t)((float)(f) / FDMC3P_VS_SCALE * (float)(1 << FDMC3P_SCALE)))
#define FDMC3P_F2CS(f)  ((int16_t)((float)(f) / FDMC3P_CS_SCALE * (float)(1 << FDMC3P_SCALE)))
static inline void PrvMc3p_DtcUpdatePolarity(FdMc3pHandle* h, int16_t current, unsigned int bit) {
  if (current > h->dtcThresh_Q15) h->dtcState |= (1 << bit);
  else if (current < -h->dtcThresh_Q15) h->dtcState &= ~(1 << bit);
}
static inline int16_t PrvMc3p_DtcComp(FdMc3pHandle* h, unsigned int bit) { return (h->dtcState & bit) ? h->dtcComp_Q15 : -h->dtcComp_Q15; }
static inline void    PrvMc3p_DtcUpdateComp(FdMc3pHandle* h) {
  h->dtcComp_Q15 = h->config.dtcActive ? (int16_t)(((float)h->config.deadtime_ns * h->config.pwm_hz * 1e-9f) * INT16_MAX + 0.5f) : 0;
}
static inline FdMc3pMode FdMc3p_Sector2Mode(FdMc3pSector sector) {
  if (sector >= FdMc3pSector_Trap1 && sector <= FdMc3pSector_Trap6) return FdMc3pMode_Trap;
  if (sector >= FdMc3pSector_Svm1 && sector <= FdMc3pSector_Svm6) return FdMc3pMode_Svm;
  return FdMc3pMode_None;
}
//@% for inst in Mc3p.instances
//@% set apiPrefix = "FdMc3p_" ~ inst.name ~ "_"
//@% set privatePrefix = "PrvMc3p_" ~ inst.name ~ "_"
void /*@ privatePrefix -@*/            SectorUpdate(FdMc3pHandle* h, FdMc3pSector sector);
void /*@ privatePrefix -@*/            HwInit(FdMc3pHandle* h);
void /*@ privatePrefix -@*/            OffsetCalib(FdMc3pHandle* h);
static inline void /*@ apiPrefix -@*/ Init(FdMc3pHandle* h) {
  h->maxDuty       = (uint16_t)((h->config.maxDuty) * 0x7FFF);
  h->minDuty       = (uint16_t)((h->config.minDuty) * 0x7FFF);
  h->dtcThresh_Q15 = FDMC3P_F2CS(h->config.dtcThresh);
  // compute deadtme compensation
  PrvMc3p_DtcUpdateComp(h);
  h->sectorLast = FdMc3pSector_Float;
  h->mode       = FdMc3pMode_None;
  /*@ privatePrefix -@*/ HwInit(h);
  //@% if device.platform != "stm32"
  if (h->config.offsetCalib) /*@ privatePrefix -@*/
    OffsetCalib(h);
  //@% endif
}
void /*@ apiPrefix -@*/               ReconfigurePwm(FdMc3pHandle* h);
void /*@ apiPrefix -@*/               BgStartConv(FdMc3pHandle* h);
void /*@ apiPrefix -@*/               ReadSync(FdMc3pHandle* h, void* scanData);
void /*@ apiPrefix -@*/               WritePhaseState(FdMc3pHandle* h, FdMc3pPhaseState stateU, FdMc3pPhaseState stateV, FdMc3pPhaseState stateW);
void /*@ apiPrefix -@*/               WritePhaseDuty(FdMc3pHandle* h, int16_t dutyU, int16_t dutyV, int16_t dutyW);
void /*@ apiPrefix -@*/               SwFault(FdMc3pHandle* h);
static inline void /*@ apiPrefix -@*/ WriteFloat(FdMc3pHandle* h) {
  /*@ apiPrefix -@*/ WritePhaseState(h, FdMc3pPhaseState_Float, FdMc3pPhaseState_Float, FdMc3pPhaseState_Float);
  /*@ apiPrefix -@*/ WritePhaseDuty(h, 0, 0, 0);
  /*@ privatePrefix -@*/ SectorUpdate(h, FdMc3pSector_Float);
  h->mode = FdMc3pMode_None;
}
static inline void /*@ apiPrefix -@*/ WriteTrap(FdMc3pHandle* h, FdMc3pSector sector, uint16_t duty) {
  if (sector < FdMc3pSector_Trap1 || sector > FdMc3pSector_Trap6) return;
  // Sector update
  if (h->sectorLast != sector) { /*@ privatePrefix -@*/
    SectorUpdate(h, sector);
  }
  h->dutyU = FdMc3p_SaturateQ15((int32_t)duty + PrvMc3p_DtcComp(h, 1 << 3));
  h->dutyV = h->dutyU;
  h->dutyW = h->dutyU;
  /*@ apiPrefix -@*/ WritePhaseDuty(h, h->dutyU, h->dutyV, h->dutyW);
}
static inline void /*@ apiPrefix -@*/ WriteSvm(FdMc3pHandle* h, int16_t alpha, int16_t beta) {
  int32_t vmax, vmin, voff, vcm;
  int32_t dutyU, dutyV, dutyW;
  /* αβ → phase (normalized Q15) */
  dutyU = alpha;
  dutyV = (-(int32_t)Q15_HALF * alpha + (int32_t)Q15_SQRT3_BY_2 * beta) >> 15;
  dutyW = (-(int32_t)Q15_HALF * alpha - (int32_t)Q15_SQRT3_BY_2 * beta) >> 15;
  /* SVPWM zero-sequence injection */
  bool b0 = (dutyU >= 0);
  bool b1 = (dutyV >= 0);
  bool b2 = (dutyW >= 0);
  // 3-bit code
  unsigned char code = (b2 << 2) | (b1 << 1) | b0;
  FdMc3pSector  sector;
  switch (code) {
  case 0b001: sector = FdMc3pSector_Svm1; break;
  case 0b011: sector = FdMc3pSector_Svm2; break;
  case 0b010: sector = FdMc3pSector_Svm3; break;
  case 0b110: sector = FdMc3pSector_Svm4; break;
  case 0b100: sector = FdMc3pSector_Svm5; break;
  case 0b101: sector = FdMc3pSector_Svm6; break;
  default: sector = FdMc3pSector_Float; break; // should not happen
  }
  // Sector update
  if (h->sectorLast != sector) { /*@ privatePrefix -@*/
    SectorUpdate(h, sector);
  }
  dutyU += PrvMc3p_DtcComp(h, 1 << 0);
  dutyV += PrvMc3p_DtcComp(h, 1 << 1);
  dutyW += PrvMc3p_DtcComp(h, 1 << 2);
  /* SVPWM zero-sequence injection */
  vmax = dutyU;
  if (dutyV > vmax) vmax = dutyV;
  if (dutyW > vmax) vmax = dutyW;
  vmin = dutyU;
  if (dutyV < vmin) vmin = dutyV;
  if (dutyW < vmin) vmin = dutyW;
  voff     = (vmax + vmin) >> 1;
  vcm      = (h->maxDuty + h->minDuty) >> 1;
  dutyU    = (dutyU - voff) + vcm;
  dutyV    = (dutyV - voff) + vcm;
  dutyW    = (dutyW - voff) + vcm;
  h->dutyU = FdMc3p_SaturateQ15(dutyU);
  h->dutyV = FdMc3p_SaturateQ15(dutyV);
  h->dutyW = FdMc3p_SaturateQ15(dutyW);
  /*@ apiPrefix -@*/ WritePhaseDuty(h, h->dutyU, h->dutyV, h->dutyW);
  h->sectorLast = sector;
}
void /*@ apiPrefix -@*/ OnSyncScan(void);
void /*@ apiPrefix -@*/ OnBgScan(void);
extern FdMc3pHandle /*@ inst.name @*/;
//@% endfor
// API
static inline void FdMc3pStatic_ScaleCompute(FdMc3pSync syncIdx, float gain, float offset, int16_t scale[2]) {
  float puScale = 0;
  if (syncIdx >= FdMc3pSync_VsBus && syncIdx <= FdMc3pSync_VsW) puScale = FDMC3P_VS_SCALE;
  else if (syncIdx >= FdMc3pSync_CsBus && syncIdx <= FdMc3pSync_CsW) puScale = FDMC3P_CS_SCALE;
  else return;
  scale[0] = (int16_t)roundf((gain / puScale) * DRV.adc2Vlt * 32768.0f * (1UL << FDMC3P_ADCRES));
  scale[1] = (int16_t)roundf(offset / DRV.adc2Vlt);
}
static inline void FdMc3pHandle_ScaleGet(FdMc3pHandle* h, FdMc3pSync syncIdx, float* gain, float* offset) {
  float scale = 0;
  if (syncIdx >= FdMc3pSync_VsBus && syncIdx <= FdMc3pSync_VsW) scale = FDMC3P_VS_SCALE;
  else if (syncIdx >= FdMc3pSync_CsBus && syncIdx <= FdMc3pSync_CsW) scale = FDMC3P_CS_SCALE;
  else return;
  *gain   = ((float)h->syncScale[syncIdx][0] * scale) / (DRV.adc2Vlt * 32768.0f * (1UL << FDMC3P_ADCRES));
  *offset = (float)h->syncScale[syncIdx][1] * DRV.adc2Vlt;
}
static inline void FdMc3pHandle_ScaleSet(FdMc3pHandle* h, FdMc3pSync syncIdx, const int16_t scale[2]) {
  h->syncScale[syncIdx][0] = scale[0];
  h->syncScale[syncIdx][1] = scale[1];
}
#ifdef __cplusplus
}
#endif
//@% from "Gen/Api.j2" import EmitApi, EmitMethod
//@% call(mode, inst) EmitApi("FdMc3p", "Mc3p", Mc3p.instances)
/*@ EmitMethod(mode, inst, "FdMc3p", "Init") @*/
/*@ EmitMethod(mode, inst, "FdMc3p", "ReconfigurePwm") @*/
/*@ EmitMethod(mode, inst, "FdMc3p", "BgStartConv") @*/
/*@ EmitMethod(mode, inst, "FdMc3p", "ReadSync", "void* scanData") @*/
/*@ EmitMethod(mode, inst, "FdMc3p", "WritePhaseState", "FdMc3pPhaseState state_u, FdMc3pPhaseState state_v, FdMc3pPhaseState state_w") @*/
/*@ EmitMethod(mode, inst, "FdMc3p", "WritePhaseDuty", "int16_t duty_u, int16_t duty_v, int16_t duty_w") @*/
/*@ EmitMethod(mode, inst, "FdMc3p", "WriteFloat") @*/
/*@ EmitMethod(mode, inst, "FdMc3p", "SwFault") @*/
/*@ EmitMethod(mode, inst, "FdMc3p", "WriteTrap", "FdMc3pSector sector, int16_t duty") @*/
/*@ EmitMethod(mode, inst, "FdMc3p", "WriteSvm", "int16_t a, int16_t b") @*/
/*@ EmitMethod(mode, inst, "FdMc3p", "ScaleSet", "FdMc3pSync syncIdx, const int16_t scale[2]", kind="shared") @*/
/*@ EmitMethod(mode, inst, "FdMc3p", "ScaleGet", "FdMc3pSync syncIdx, float* gain, float* offset", kind="shared") @*/
/*@ EmitMethod(mode, inst, "FdMc3p", "ScaleCompute", "FdMc3pSync syncIdx, float gain, float offset, int16_t scale[2]", kind="static") @*/
/*@ EmitMethod(mode, inst, "FdMc3p", "EmergencyShutdown", kind="static") @*/
//@% endcall

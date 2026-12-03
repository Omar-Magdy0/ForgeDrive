#include "PosDriver.h"
#include "math/qmath.h"
#include "sil.h"
#include "trig.h"
#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
PosDriver                  POS1;
__attribute__((weak)) void POS1_CommCallback() {};
void                       PosDriver::Init() {}
void                       PosDriver::Reset(int64_t theta_Q31) {}
void                       PosDriver::GetThetaOmega(int64_t& theta_Q31, int32_t& omega_Q15, uint8_t pp) {
  theta_Q31 = Fd::RadToQ31(sil.state.theta);
  omega_Q15 = Fd::FToQ15<int32_t>(sil.state.omega / (2.0 * M_PI));
}
void PosDriver::GetETheta(int16_t& theta_Q15, uint8_t pp) { theta_Q15 = Fd::RadToQ15(sil.state.theta * sil.param.motor_pp); }
void PosDriver::PTickEnter(uint32_t pTick) {
  // Operations here
  last_pTick   = pTick;
  tick_context = PTICK_CTX;
};
void PosDriver::PTickExit() {}
void PosDriver::XTickEnter(uint32_t pTick) {
  last_pTick   = pTick;
  tick_context = XTICK_CTX;
}
void PosDriver::XTickExit() {}
void PosDriver::SetCommDelay(uint32_t delay_us) {}

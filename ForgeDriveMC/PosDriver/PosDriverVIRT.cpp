#include "PosDriver.h"
void      PosDriver::Init() {}
void      PosDriver::Reset(int64_t Theta_q32p31) {}
void      PosDriver::GetThetaOmega(int64_t& Theta_q32p31, int32_t& Omega_q16p15, uint8_t pp) {}
void      PosDriver::GetETheta(int16_t& Theta_Q15, uint8_t pp) {}
void      PosDriver::PTickEnter(uint32_t pTick) {} // entering pwm loop
void      PosDriver::PTickExit() {}                // exiting pwm loop
void      PosDriver::XTickEnter(uint32_t pTick) {} // entering motor control tick
void      PosDriver::XTickExit() {}                // exit
void      PosDriver::SetCommDelay(uint32_t delay_us) {}
PosDriver POS1;
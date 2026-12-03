#pragma once
#include <stdint.h>
class PosDriver {
  static constexpr uint8_t PTICK_CTX = 1;
  static constexpr uint8_t XTICK_CTX = 2;
  uint32_t                 last_pTick;
  uint8_t                  tick_context = 0;
public:
  void Init();
  void Reset(int64_t theta_Q31);
  void GetThetaOmega(int64_t& theta_Q31, int32_t& omega_Q15, uint8_t pp);
  void GetETheta(int16_t& theta_Q15, uint8_t pp);
  void PTickEnter(uint32_t pTick); // entering pwm loop
  void PTickExit();                // exiting pwm loop
  void XTickEnter(uint32_t pTick); // entering motor control tick
  void XTickExit();                // exit
  void SetCommDelay(uint32_t delay_us);
};
extern PosDriver           POS1;
extern PosDriver           POS2;
__attribute__((weak)) void POS1_CommCallback();
__attribute__((weak)) void POS2_CommCallback();
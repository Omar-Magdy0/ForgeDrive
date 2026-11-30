
#pragma once
#include "Mc3p.h"
#include "PmsmControlTypes.h"
#include "fdmc.pb.h"
#include "qmath.h"
#include <cstdint>
#define PMSMCONTROL_MODEDECL(mode)     \
  void mode##Init();                   \
  void mode##OnEnter(McMode prev_mct); \
  void mode##OnExit();                 \
  void mode##PwmLoop();                \
  void mode##XmcLoop();
struct PmsmControl {
  const ConfigGen   conf;
  volatile uint32_t xTicks{};
  uint32_t          xTicksPeriod_ns{};
  volatile uint32_t pTicks{};         /** PWM period in ticks (timer ticks). */
  uint32_t          pwm_hz{};         /** PWM carrier frequency (Hz). */
  uint32_t          pTickPeriod_ns{}; /** PWM tick period (us). */
  void (*onFault)(void* ctx, PmsmFault f);
  static constexpr inline float vs2f(int32_t voltage_q31) { return FDMC3P_VS2F(voltage_q31); }
  static constexpr inline float cs2f(int32_t current_q31) { return FDMC3P_CS2F(current_q31); }
  static constexpr inline float theta2f(int32_t eAngle_q31) { return (float)eAngle_q31 * (Fd::Pi / INT32_MAX); }
  static constexpr inline float Torque2ETorque(float t, float inv_kt) { return (t * inv_kt); }
  static constexpr inline float eTorque2Torque(float it, float kt) { return (it * kt); }
  inline uint32_t               xTicks2us(uint32_t ticks) const { return ((uint64_t)ticks * xTicksPeriod_ns) / 1000; };
  inline uint32_t               xTicks2ms(uint32_t ticks) const { return xTicks2us(ticks) / 1000; };
  union {
    FdMc3pSvmData  svm;
    FdMc3pTrapData trap;
  } eSyncMeas{};
  // Control variables
  CoreState   state;
  CoreControl control;
  PmsmModel   model;
  // Foc
  FocState focState;
  PMSMCONTROL_MODEDECL(Foc);
  // Scom
  ScommState  scommState;
  ConfigScomm scommCfg;
  PMSMCONTROL_MODEDECL(Scomm);
  // Internal Set/Get/Transition
  void SetControlMode(McMode mcMode);
  void PwmConfigUpdate(ConfigPwm cfg);
  void ConfigGenUpdate();
  void ModelUpdate();
  // API
  PmsmControl(void (*_onFault)(void*, PmsmFault), const ConfigGen& _conf) : conf(_conf), onFault(_onFault) {};
  PmsmErr      SetSetpoint(Setpoint sp);
  Setpoint     GetSetpoint() const;
  PmsmErr      SetModel(PmsmModel m);
  PmsmModel    GetModel() const;
  PmsmErr      SetControlMode(ControlMode mode);
  ControlMode  GetControlMode() const;
  PmsmErr      SetConfigPwm(ConfigPwm cfg);
  ConfigPwm    GetConfigPwm() const;
  PmsmErr      SetConfigAnalog(ConfigAnalog cfg);
  ConfigAnalog GetConfigAnalog() const;
  PmsmErr      SetPid(Pid pid);
  Pid          GetPid(PidType n) const;
  PmsmErr      SetConfigScomm(ConfigScomm cfg);
  ConfigScomm  GetConfigScomm() const;
  PmsmErr      ClearFault();
  uint32_t     GetFault() const;
  PmsmErr      Init();
  void         PwmLoop();
  void         XmcLoop();
};

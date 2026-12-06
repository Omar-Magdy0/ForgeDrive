#pragma once
#include "qmath.h"
namespace Fd {
struct Pid_Q31 {
public:
  int32_t A[3]{};
  int32_t x[3]{};
  struct Gains {
    int32_t A[3];
  };
  static Gains GainCompute(float kp, float ki, float kd) { return {{FToQ31(kp + ki + kd), FToQ31(-kp - 2.0f * kd), FToQ31(kd)}}; }
  bool         GainUpdate(const Gains& gains) {
    A[0] = gains.A[0];
    A[1] = gains.A[1];
    A[2] = gains.A[2];
    return true;
  }
  bool GainUpdate(float kp, float ki, float kd) { return GainUpdate(GainCompute(kp, ki, kd)); }
  void GetGain(float& kp, float& ki, float& kd) const {
    float a0 = Q31ToF(A[0]);
    float a1 = Q31ToF(A[1]);
    float a2 = Q31ToF(A[2]);
    kd       = a2;
    kp       = -a1 - 2.0f * a2;
    ki       = a0 + a1 + a2;
  }
  Pid_Q31() {};
  Pid_Q31(float kp, float ki, float kd) { GainUpdate(kp, ki, kd); };
  int64_t Step(int32_t e) {
    int64_t            acum     = 0;
    constexpr uint32_t remMask  = ((1U << 31) - 1U);
    acum                       += (int64_t)A[0] * e;
    acum                       += (int64_t)A[1] * x[0];
    acum                       += (int64_t)A[2] * x[1];
    acum                       += x[2];
    x[2]                        = acum & remMask;
    x[1]                        = x[0];
    x[0]                        = e;
    return acum >> 31;
  }
  void Reset() {
    x[0] = 0;
    x[1] = 0;
    x[2] = 0;
  }
};
struct Pid_Q15 {
public:
  int16_t A[3]{};
  int16_t x[3]{};
  struct Gains {
    int16_t A[3];
  };
  static Gains GainCompute(float kp, float ki, float kd) { return {{FToQ15(kp + ki + kd), FToQ15(-kp - 2.0f * kd), FToQ15(kd)}}; }
  bool         GainUpdate(const Gains& gains) {
    A[0] = gains.A[0];
    A[1] = gains.A[1];
    A[2] = gains.A[2];
    return true;
  }
  bool GainUpdate(float kp, float ki, float kd) { return GainUpdate(GainCompute(kp, ki, kd)); }
  void GetGain(float& kp, float& ki, float& kd) const {
    float a0 = Q15ToF(A[0]);
    float a1 = Q15ToF(A[1]);
    float a2 = Q15ToF(A[2]);
    kd       = a2;
    kp       = -a1 - 2.0f * a2;
    ki       = a0 + a1 + a2;
  }
  Pid_Q15() {};
  Pid_Q15(float kp, float ki, float kd) { GainUpdate(kp, ki, kd); };
  int32_t Step(int16_t e) {
    int64_t            acum     = 0;
    constexpr uint32_t remMask  = (1U << 15) - 1U;
    acum                       += (int32_t)A[0] * e;
    acum                       += (int32_t)A[1] * x[0];
    acum                       += (int32_t)A[2] * x[1];
    acum                       += x[2];
    x[2]                        = acum & remMask;
    x[1]                        = x[0];
    x[0]                        = e;
    return int32_t(acum >> 15);
  }
  void Reset() {
    x[0] = 0;
    x[1] = 0;
    x[2] = 0;
  }
};
FORCE_INLINE void Clarke(float Ia, float Ib, float& alpha, float& beta) {
  alpha = Ia;
  beta  = (Ia + 2.0f * Ib) * InvSqrt3;
}
FORCE_INLINE void InvClarke(float alpha, float beta, float& Ia, float& Ib) {
  Ia = alpha;
  Ib = -Half * alpha + Sqrt3By2 * beta;
}
FORCE_INLINE void Park(float alpha, float beta, float sin, float cos, float& d, float& q) {
  d = alpha * cos + beta * sin;
  q = beta * cos - alpha * sin;
}
FORCE_INLINE void InvPark(float d, float q, float sin, float cos, float& alpha, float& beta) {
  alpha = d * cos - q * sin;
  beta  = d * sin + q * cos;
}
// Q31
FORCE_INLINE void Clarke_Q31(int32_t Ia, int32_t Ib, int32_t& alpha, int32_t& beta) {
  alpha = Ia;
  beta  = Sat_Q31(((int64_t)Ia + 2LL * Ib) * InvSqrt3_Q31 >> 31);
}
FORCE_INLINE void InvClarke_Q31(int32_t alpha, int32_t beta, int32_t& Ia, int32_t& Ib) {
  Ia            = alpha;
  int64_t accum = -(int64_t)alpha * Half_Q31 + (int64_t)beta * Sqrt3By2_Q31;
  Ib            = Sat_Q31(accum >> 31);
}
FORCE_INLINE void Park_Q31(int32_t alpha, int32_t beta, int32_t sin, int32_t cos, int32_t& d, int32_t& q) {
  int64_t d_accum = ((int64_t)alpha * cos >> 31) + ((int64_t)beta * sin >> 31);
  int64_t q_accum = ((int64_t)beta * cos >> 31) - ((int64_t)alpha * sin >> 31);
  d               = Sat_Q31(d_accum);
  q               = Sat_Q31(q_accum);
}
FORCE_INLINE void InvPark_Q31(int32_t d, int32_t q, int32_t sin, int32_t cos, int32_t& alpha, int32_t& beta) {
  int64_t alpha_accum = ((int64_t)d * cos >> 31) - ((int64_t)q * sin >> 31);
  int64_t beta_accum  = ((int64_t)d * sin >> 31) + ((int64_t)q * cos >> 31);
  alpha               = Sat_Q31(alpha_accum);
  beta                = Sat_Q31(beta_accum);
}
// Q15
FORCE_INLINE void Clarke_Q15(int16_t Ia, int16_t Ib, int16_t& alpha, int16_t& beta) {
  alpha         = Ia;
  int32_t accum = ((int32_t)Ia + 2 * (int32_t)Ib) * InvSqrt3_Q15;
  beta          = Sat_Q15(accum >> 15);
}
FORCE_INLINE void InvClarke_Q15(int16_t alpha, int16_t beta, int16_t& Ia, int16_t& Ib) {
  Ia            = alpha;
  int32_t accum = -(int32_t)alpha * Half_Q15 + (int32_t)beta * Sqrt3By2_Q15;
  Ib            = Sat_Q15(accum >> 15);
}
FORCE_INLINE void Park_Q15(int16_t alpha, int16_t beta, int16_t sin, int16_t cos, int16_t& d, int16_t& q) {
  int32_t d_accum = (int32_t)alpha * cos + (int32_t)beta * sin;
  int32_t q_accum = (int32_t)beta * cos - (int32_t)alpha * sin;
  d               = Sat_Q15(d_accum >> 15);
  q               = Sat_Q15(q_accum >> 15);
}
FORCE_INLINE void InvPark_Q15(int16_t d, int16_t q, int16_t sin, int16_t cos, int16_t& alpha, int16_t& beta) {
  int32_t alpha_accum = (int32_t)d * cos - (int32_t)q * sin;
  int32_t beta_accum  = (int32_t)d * sin + (int32_t)q * cos;
  alpha               = Sat_Q15(alpha_accum >> 15);
  beta                = Sat_Q15(beta_accum >> 15);
}
// Max Alpha Min Beta Smort Wizardry
static inline uint32_t MaxaMinb_UQ31(int32_t i1, int32_t i2) {
  uint32_t a   = SatAbs_Q31(i1);
  uint32_t b   = SatAbs_Q31(i2);
  uint32_t max = a > b ? a : b;
  uint32_t min = a > b ? b : a;
  uint32_t z0  = (MulAdd_Q31(MaxaMinbA0_Q31, max, MaxaMinbB0_Q31, min) >> 31);
  uint32_t z1  = (MulAdd_Q31(MaxaMinbA1_Q31, max, MaxaMinbB1_Q31, min) >> 31);
  return (z0 > z1 ? z0 : z1);
}
static inline uint16_t MaxaMinb_UQ15(int16_t i1, int16_t i2) {
  uint16_t a   = SatAbs_Q15(i1);
  uint16_t b   = SatAbs_Q15(i2);
  uint16_t max = a > b ? a : b;
  uint16_t min = a > b ? b : a;
  uint16_t z0  = (MulAdd_Q15(MaxaMinbA0_Q15, max, MaxaMinbB0_Q15, min) >> 15);
  uint16_t z1  = (MulAdd_Q15(MaxaMinbA1_Q15, max, MaxaMinbB1_Q15, min) >> 15);
  return (z0 > z1 ? z0 : z1);
}
} // namespace Fd
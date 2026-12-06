
#pragma once
#include "arm_math.h"
#include "qmath.h"
namespace Fd {
template <typename T = int32_t> FORCE_INLINE T RadToQ31(float rad) {
  double phase = std::fmod(static_cast<double>(rad), 2.0 * Fd::Pi);
  if (phase < 0.0) phase += 2.0 * Fd::Pi;
  return static_cast<T>(static_cast<int64_t>(phase * (1073741824.0 / Fd::Pi)) & 0x7FFFFFFF);
}
template <typename T> FORCE_INLINE float       Q31ToRad(T angle) { return (angle & 0x7FFFFFFF) * (Fd::Pi / 1073741824.0); }
template <typename T = int16_t> FORCE_INLINE T RadToQ15(float rad) {
  double phase = std::fmod(static_cast<double>(rad), 2.0 * Fd::Pi);
  if (phase < 0.0) phase += 2.0 * Fd::Pi;
  return static_cast<T>(static_cast<int32_t>(phase * (16384.0 / Fd::Pi)) & 0x7FFF);
}
template <typename T> FORCE_INLINE float Q15ToRad(T angle) { return (angle & 0x7FFF) * (Fd::Pi / 16384.0); }
//
FORCE_INLINE float   Sin(float angle) { return arm_sin_f32(angle); }
FORCE_INLINE float   Cos(float angle) { return arm_cos_f32(angle); }
FORCE_INLINE void    SinCos(float angle, float& sin, float& cos) { arm_sin_cos_f32(angle, &sin, &cos); }
FORCE_INLINE float   Atan(float value) { return atan2f(value, 1.0f); }
FORCE_INLINE float   Atan2(float y, float x) { return atan2f(y, x); }
FORCE_INLINE int32_t Sin_Q31(int32_t angle) { return arm_sin_q31(angle); }
FORCE_INLINE int32_t Cos_Q31(int32_t angle) { return arm_cos_q31(angle); }
FORCE_INLINE void    SinCos_Q31(int32_t angle, int32_t& sin, int32_t& cos) { arm_sin_cos_q31(angle, &sin, &cos); }
FORCE_INLINE int16_t Sin_Q15(int16_t angle) { return arm_sin_q15(angle); }
FORCE_INLINE int16_t Cos_Q15(int16_t angle) { return arm_cos_q15(angle); }
FORCE_INLINE void    SinCos_Q15(int16_t angle, int16_t& sin, int16_t& cos) {
  sin = Sin_Q15(angle);
  cos = Cos_Q15(angle);
}
} // namespace Fd

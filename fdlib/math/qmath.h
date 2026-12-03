#pragma once
#include <cmath>
#include <stdint.h>
#define FORCE_INLINE __attribute__((always_inline)) static inline
#if defined(__arm__) || defined(__thumb__) || defined(_M_ARM)
extern "C" {
#include "cmsis_gcc.h"
}
#endif
namespace Fd {
template <typename T, typename U> FORCE_INLINE constexpr auto                 Min(T a, U b) { return a < b ? a : b; }
template <typename T, typename U> FORCE_INLINE constexpr auto                 Max(T a, U b) { return a > b ? a : b; }
template <typename T, typename Min, typename Max> FORCE_INLINE constexpr auto Clamp(T value, Min min, Max max) {
  return value < min ? min : (value > max ? max : value);
}
template <typename T> FORCE_INLINE constexpr T    Abs(T value) { return value < T{0} ? -value : value; }
template <typename T> FORCE_INLINE constexpr bool NearEqual(T a, T b, T tolerance) { return Abs(a - b) <= tolerance; }
template <typename T> FORCE_INLINE constexpr bool InRange(T value, T min, T max) { return value >= min && value <= max; }
template <typename T> FORCE_INLINE constexpr bool NearRange(T value, T min, T max, T tolerance) { return value >= min - tolerance && value <= max + tolerance; }
//
#include <limits>
#include <type_traits>
template <typename T = int16_t> FORCE_INLINE constexpr T FToQ15(float value) {
  static_assert(std::is_integral_v<T>);
  float scaled = static_cast<float>(value) * 32768.0;
  if (scaled <= static_cast<float>(std::numeric_limits<T>::min())) return std::numeric_limits<T>::min();
  if (scaled >= static_cast<float>(std::numeric_limits<T>::max())) return std::numeric_limits<T>::max();
  return static_cast<T>(scaled);
}
template <typename T> FORCE_INLINE constexpr float       Q15ToF(T value) { return static_cast<float>(value) * (1.0f / 32768.0f); }
template <typename T = int32_t> FORCE_INLINE constexpr T FToQ31(float value) {
  static_assert(std::is_integral_v<T>);
  float scaled = static_cast<float>(value) * 2147483648.0;
  if (scaled <= static_cast<float>(std::numeric_limits<T>::min())) return std::numeric_limits<T>::min();
  if (scaled >= static_cast<float>(std::numeric_limits<T>::max())) return std::numeric_limits<T>::max();
  return static_cast<T>(scaled);
}
template <typename T> FORCE_INLINE constexpr float        Q31ToF(T value) { return static_cast<float>(value) * (1.0f / 2147483648.0f); }
template <typename T = uint16_t> FORCE_INLINE constexpr T FToUQ15(float value) {
  static_assert(std::is_integral_v<T> && std::is_unsigned_v<T>);
  return FToQ15<T>(value);
}
template <typename T> FORCE_INLINE constexpr float UQ15ToF(T value) {
  static_assert(std::is_integral_v<T> && std::is_unsigned_v<T>);
  return Q15ToF(value);
}
template <typename T = uint32_t> FORCE_INLINE constexpr T FToUQ31(float value) {
  static_assert(std::is_integral_v<T> && std::is_unsigned_v<T>);
  return FToQ31<T>(value);
}
template <typename T> FORCE_INLINE constexpr float UQ31ToF(T value) {
  static_assert(std::is_integral_v<T> && std::is_unsigned_v<T>);
  return Q31ToF(value);
}
//
inline constexpr float   MaxaMinbA0     = (127.0 / 128.0);
inline constexpr float   MaxaMinbA1     = (27.0 / 32.0);
inline constexpr float   MaxaMinbB0     = (3.0 / 16.0);
inline constexpr float   MaxaMinbB1     = (71.0 / 128.0);
inline constexpr float   Pi             = 3.14159265358979323846f;
inline constexpr float   TwoPi          = 2.0f * Pi;
inline constexpr float   HalfPi         = 0.5f * Pi;
inline constexpr float   QuarterPi      = 0.25f * Pi;
inline constexpr float   InvPi          = 1.0f / Pi;
inline constexpr float   InvTwoPi       = 1.0f / TwoPi;
inline constexpr float   E              = 2.71828182845904523536f;
inline constexpr float   Ln2            = 0.69314718055994530942f;
inline constexpr float   Ln10           = 2.30258509299404568402f;
inline constexpr float   Log2E          = 1.44269504088896340736f;
inline constexpr float   Log10E         = 0.43429448190325182765f;
inline constexpr float   Sqrt2          = 1.41421356237309504880f;
inline constexpr float   InvSqrt2       = 0.70710678118654752440f;
inline constexpr float   Sqrt3          = 1.73205080756887729352f;
inline constexpr float   InvSqrt3       = 0.57735026918962576451f;
inline constexpr float   Half           = 0.5f;
inline constexpr float   Sqrt3By2       = 0.8660254037844386f;
inline constexpr int16_t InvSqrt3_Q15   = FToQ15(InvSqrt3);
inline constexpr int16_t Half_Q15       = FToQ15(Half);
inline constexpr int16_t Sqrt3By2_Q15   = FToQ15(Sqrt3By2);
inline constexpr int32_t InvSqrt3_Q31   = FToQ31(InvSqrt3);
inline constexpr int32_t Half_Q31       = FToQ31(Half);
inline constexpr int32_t Sqrt3By2_Q31   = FToQ31(Sqrt3By2);
inline constexpr float   Kilo           = 1e3;
inline constexpr float   Mega           = 1e6;
inline constexpr float   Giga           = 1e9;
inline constexpr float   Milli          = 1e-3;
inline constexpr float   Micro          = 1e-6;
inline constexpr float   Nano           = 1e-9;
inline constexpr float   Pico           = 1e-12;
inline constexpr float   DegToRad       = Pi / 180.0f;
inline constexpr float   RadToDeg       = 180.0f / Pi;
inline constexpr int32_t MaxaMinbA0_Q31 = static_cast<int32_t>(MaxaMinbA0 * INT32_MAX);
inline constexpr int32_t MaxaMinbA1_Q31 = static_cast<int32_t>(MaxaMinbA1 * INT32_MAX);
inline constexpr int32_t MaxaMinbB0_Q31 = static_cast<int32_t>(MaxaMinbB0 * INT32_MAX);
inline constexpr int32_t MaxaMinbB1_Q31 = static_cast<int32_t>(MaxaMinbB1 * INT32_MAX);
inline constexpr int16_t MaxaMinbA0_Q15 = static_cast<int16_t>(MaxaMinbA0 * INT16_MAX);
inline constexpr int16_t MaxaMinbA1_Q15 = static_cast<int16_t>(MaxaMinbA1 * INT16_MAX);
inline constexpr int16_t MaxaMinbB0_Q15 = static_cast<int16_t>(MaxaMinbB0 * INT16_MAX);
inline constexpr int16_t MaxaMinbB1_Q15 = static_cast<int16_t>(MaxaMinbB1 * INT16_MAX);
// =============================================================================
// Saturation Arthematic
// =============================================================================
FORCE_INLINE int16_t  SatNeg_Q15(int16_t x) { return x == INT16_MIN ? INT16_MAX : (int16_t)-x; }
FORCE_INLINE int32_t  SatNeg_Q31(int32_t x) { return x == INT32_MIN ? INT32_MAX : -x; }
FORCE_INLINE uint16_t SatAbs_Q15(int16_t x) { return x == INT16_MIN ? INT16_MAX : (int16_t)(x < 0 ? -x : x); }
FORCE_INLINE uint32_t SatAbs_Q31(int32_t x) { return x == INT32_MIN ? INT32_MAX : (x < 0 ? -x : x); }
FORCE_INLINE int16_t  Sat_Q15(int32_t value) { return value > INT16_MAX ? INT16_MAX : value < INT16_MIN ? INT16_MIN : (int16_t)value; }
FORCE_INLINE int16_t  Sat_Q15(int64_t value) { return value > INT16_MAX ? INT16_MAX : value < INT16_MIN ? INT16_MIN : (int16_t)value; }
FORCE_INLINE int32_t  Sat_Q31(int64_t value) { return value > INT32_MAX ? INT32_MAX : value < INT32_MIN ? INT32_MIN : (int32_t)value; }
FORCE_INLINE int16_t  SatAdd_Q15(int16_t a, int16_t b) { return Sat_Q15((int32_t)a + b); }
FORCE_INLINE int32_t  SatAdd_Q31(int32_t a, int32_t b) { return Sat_Q31((int64_t)a + b); }
FORCE_INLINE int16_t  SatSub_Q15(int16_t a, int16_t b) { return Sat_Q15((int32_t)a - b); }
FORCE_INLINE int32_t  SatSub_Q31(int32_t a, int32_t b) { return Sat_Q31((int64_t)a - b); }
FORCE_INLINE int64_t  MulAdd_Q15(int32_t a, int32_t b) {
  int32_t p0 = static_cast<int16_t>(a) * static_cast<int16_t>(b);
  int32_t p1 = static_cast<int16_t>(a >> 16) * static_cast<int16_t>(b >> 16);
  return (int64_t)p0 + p1;
}
FORCE_INLINE int64_t MulAdd_Q15(int16_t a, int16_t x, int16_t b, int16_t y) {
  int32_t p0 = (int32_t)a * x;
  int32_t p1 = (int32_t)b * y;
  return (int64_t)p0 + p1;
}
FORCE_INLINE int64_t MulAdd_Q31(int32_t a, int32_t x, int32_t b, int32_t y) {
  int64_t p0 = (int64_t)a * x;
  int64_t p1 = (int64_t)b * y;
  return (p0 + p1);
}
FORCE_INLINE int64_t MulAcc_Q15(int64_t acc, int32_t a, int32_t b) {
  int32_t p0 = static_cast<int16_t>(a) * static_cast<int16_t>(b);
  int32_t p1 = static_cast<int16_t>(a >> 16) * static_cast<int16_t>(b >> 16);
  return acc + (int64_t)p0 + p1;
}
FORCE_INLINE int64_t MulAcc_Q15(int64_t acc, int16_t a, int16_t x) {
  int32_t p = (int32_t)a * x;
  return acc + p;
}
FORCE_INLINE int64_t MulAcc_Q31(int64_t acc, int32_t a, int32_t x) {
  int64_t p = (int64_t)a * x;
  return acc + p;
}
FORCE_INLINE constexpr float Sqrt(float value) { return __builtin_sqrtf(value); }
FORCE_INLINE constexpr float Reciprocal(float value) { return 1.0f / value; }
FORCE_INLINE constexpr float ReciprocalSqrt(float value) { return 1.0f / __builtin_sqrtf(value); }
FORCE_INLINE constexpr float Square(float value) { return value * value; }
FORCE_INLINE constexpr float Cube(float value) { return value * value * value; }
FORCE_INLINE constexpr float Hypot(float x, float y) { return __builtin_hypotf(x, y); }
FORCE_INLINE constexpr float Lerp(float a, float b, float t) { return a + (b - a) * t; }
FORCE_INLINE constexpr float Sign(float value) { return (value > 0.0f) - (value < 0.0f); }
FORCE_INLINE constexpr float SquareSum(float x, float y) { return x * x + y * y; }
} // namespace Fd
#include "control.h"
#include "trig.h"
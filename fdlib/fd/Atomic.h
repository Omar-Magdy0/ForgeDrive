#pragma once
#include "Drv.h"
#include <stdbool.h>
#include <stdint.h>

// Pair each Begin with End in reverse order, including on early returns.
// Native operations bypass the driver. To protect a multi-step transaction,
// all participants must take the guard. Fallback operations nest guards.
typedef struct {
  FdDrvAtomicState state;
} FdAtomicGuard;

static inline FdAtomicGuard FdAtomicGuard_Begin(void) {
  FdAtomicGuard guard = {FdDrv_AtomicStart()};
  return guard;
}

static inline void FdAtomicGuard_End(FdAtomicGuard guard) {
  FdDrv_AtomicEnd(guard.state);
}

// Use the same storage and compiler atomics in C99 and C++. Only select
// always-lock-free operations so embedded builds never require libatomic.
// Keep target flags and this setting consistent across translation units.
#ifndef FD_USE_NATIVE_ATOMICS
#if defined(__ATOMIC_SEQ_CST) && (defined(__GNUC__) || defined(__clang__))
#define FD_USE_NATIVE_ATOMICS 1
#else
#define FD_USE_NATIVE_ATOMICS 0
#endif
#endif

#if FD_USE_NATIVE_ATOMICS
#define FD_ATOMIC_NATIVE(Name, action)                                              \
  if (__alignof__(Name) >= sizeof(Name) &&                                          \
      __atomic_always_lock_free(sizeof(Name), 0)) {                                 \
    action;                                                                         \
  }
#else
#define FD_ATOMIC_NATIVE(Name, action)
#endif

// Native accesses are sequentially consistent. Do not pack these types.
// Initialize before sharing, e.g. FdAtomicU32 count = {0}. Once shared,
// use these functions for every access. Exchange and Fetch* return the old
// value. CompareExchange updates *expected on failure.
#define FD_DEFINE_ATOMIC(Name, T)                                                   \
  typedef struct { T value; } Name;                                                 \
  static inline T Name##_Load(const volatile Name* obj) {                           \
    FD_ATOMIC_NATIVE(Name, return __atomic_load_n(&obj->value, __ATOMIC_SEQ_CST))   \
    FdAtomicGuard guard = FdAtomicGuard_Begin();                                    \
    T value = obj->value;                                                           \
    FdAtomicGuard_End(guard);                                                       \
    return value;                                                                   \
  }                                                                                 \
  static inline void Name##_Store(volatile Name* obj, T value) {                    \
    FD_ATOMIC_NATIVE(Name, __atomic_store_n(&obj->value, value, __ATOMIC_SEQ_CST);  \
                        return)                                                     \
    FdAtomicGuard guard = FdAtomicGuard_Begin();                                    \
    obj->value = value;                                                             \
    FdAtomicGuard_End(guard);                                                       \
  }                                                                                 \
  static inline T Name##_Exchange(volatile Name* obj, T value) {                    \
    FD_ATOMIC_NATIVE(Name, return __atomic_exchange_n(&obj->value, value,           \
                                                   __ATOMIC_SEQ_CST))               \
    FdAtomicGuard guard = FdAtomicGuard_Begin();                                    \
    T old = obj->value;                                                             \
    obj->value = value;                                                             \
    FdAtomicGuard_End(guard);                                                       \
    return old;                                                                     \
  }                                                                                 \
  static inline bool Name##_CompareExchange(volatile Name* obj, T* expected,        \
                                            T desired) {                            \
    FD_ATOMIC_NATIVE(Name, return __atomic_compare_exchange_n(                      \
        &obj->value, expected, desired, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)) \
    FdAtomicGuard guard = FdAtomicGuard_Begin();                                    \
    T old = obj->value;                                                             \
    bool match = old == *expected;                                                  \
    if (match) obj->value = desired;                                                \
    else *expected = old;                                                           \
    FdAtomicGuard_End(guard);                                                       \
    return match;                                                                   \
  }

#define FD_DEFINE_FETCH(Name, T, Op, fn, op)                                        \
  static inline T Name##_Fetch##Op(volatile Name* obj, T operand) {                 \
    FD_ATOMIC_NATIVE(Name, return __atomic_fetch_##fn(&obj->value, operand,         \
                                                   __ATOMIC_SEQ_CST))               \
    FdAtomicGuard guard = FdAtomicGuard_Begin();                                    \
    T old = obj->value;                                                             \
    obj->value = (T)(old op operand);                                               \
    FdAtomicGuard_End(guard);                                                       \
    return old;                                                                     \
  }

#define FD_DEFINE_ATOMIC_UINT(Name, T)                                              \
  FD_DEFINE_ATOMIC(Name, T)                                                         \
  FD_DEFINE_FETCH(Name, T, Add, add, +)                                             \
  FD_DEFINE_FETCH(Name, T, Sub, sub, -)                                             \
  FD_DEFINE_FETCH(Name, T, And, and, &)                                             \
  FD_DEFINE_FETCH(Name, T, Or, or, |)                                               \
  FD_DEFINE_FETCH(Name, T, Xor, xor, ^)

FD_DEFINE_ATOMIC(FdAtomicBool, bool)
FD_DEFINE_ATOMIC_UINT(FdAtomicU8, uint8_t)
FD_DEFINE_ATOMIC_UINT(FdAtomicU16, uint16_t)
FD_DEFINE_ATOMIC_UINT(FdAtomicU32, uint32_t)
FD_DEFINE_ATOMIC_UINT(FdAtomicU64, uint64_t)

#undef FD_ATOMIC_NATIVE
#undef FD_DEFINE_ATOMIC_UINT
#undef FD_DEFINE_FETCH
#undef FD_DEFINE_ATOMIC

#ifdef __cplusplus
#ifndef FD_HAS_STD_ATOMIC
#if defined(__has_include)
#if __has_include(<atomic>)
#define FD_HAS_STD_ATOMIC 1
#endif
#endif
#endif
#ifndef FD_HAS_STD_ATOMIC
#define FD_HAS_STD_ATOMIC 0
#endif
#if FD_HAS_STD_ATOMIC
#include <atomic>
#endif
#include <stddef.h>
#include <type_traits>
#include <string.h>
namespace Fd {
class AtomicGuard {
public:
  AtomicGuard() noexcept : guard(FdAtomicGuard_Begin()) {}
  ~AtomicGuard() noexcept { FdAtomicGuard_End(guard); }
  AtomicGuard(const AtomicGuard&)            = delete;
  AtomicGuard& operator=(const AtomicGuard&) = delete;
private:
  const FdAtomicGuard guard;
};
// The driver serializes every operation, even when relaxed ordering is
// requested. Each read-modify-write holds one guard for the whole operation.
template <typename T> class AtomicFallback {
  static_assert(std::is_trivially_copyable_v<T>, "Atomic values must be trivially copyable");
#if FD_HAS_STD_ATOMIC
  using Order = std::memory_order;
  static constexpr Order defaultOrder = std::memory_order_seq_cst;
#else
  enum class Order { guarded };
  static constexpr Order defaultOrder = Order::guarded;
#endif
  using Operand = std::conditional_t<std::is_pointer_v<T>, ptrdiff_t, T>;

public:
  static constexpr bool is_always_lock_free = false;
  bool is_lock_free() const noexcept { return false; }

  constexpr AtomicFallback(T val = T{}) noexcept : value(val) {}
  T load(Order = defaultOrder) const noexcept {
    AtomicGuard guard;
    return value;
  }
  void store(T val, Order = defaultOrder) noexcept {
    AtomicGuard guard;
    value = val;
  }
  T exchange(T val, Order = defaultOrder) noexcept {
    AtomicGuard guard;
    T prev = value;
    value = val;
    return prev;
  }

  bool compare_exchange_strong(T& expected, T desired, Order = defaultOrder) noexcept {
    AtomicGuard guard;
    if constexpr (std::is_integral_v<T> || std::is_pointer_v<T>) {
      if (value != expected) {
        expected = value;
        return false;
      }
    } else {
      // Compare representations (including the sign of zero), not operator==.
#if __cplusplus >= 202002L && defined(__has_builtin)
#if __has_builtin(__builtin_clear_padding)
      // C++20 compare-exchange ignores padding outside the value representation.
      __builtin_clear_padding(&value);
      __builtin_clear_padding(&expected);
#endif
#endif
      if (memcmp(&value, &expected, sizeof(T)) != 0) {
        memcpy(&expected, &value, sizeof(T));
        return false;
      }
    }
    value = desired;
    return true;
  }
  bool compare_exchange_strong(T& expected, T desired, Order success, Order) noexcept {
    return compare_exchange_strong(expected, desired, success);
  }
  bool compare_exchange_weak(T& expected, T desired, Order success, Order failure) noexcept {
    return compare_exchange_strong(expected, desired, success, failure);
  }
  bool compare_exchange_weak(T& expected, T desired, Order order = defaultOrder) noexcept {
    return compare_exchange_strong(expected, desired, order);
  }

  T fetch_add(Operand arg, Order = defaultOrder) noexcept {
    AtomicGuard guard;
    T prev = value;
    if constexpr (std::is_integral_v<T>) {
      // Use unsigned arithmetic so signed counters can wrap without overflow.
      using U = std::make_unsigned_t<T>;
      value = static_cast<T>(static_cast<U>(prev) + static_cast<U>(arg));
    } else {
      value += arg;
    }
    return prev;
  }
  T fetch_sub(Operand arg, Order = defaultOrder) noexcept {
    AtomicGuard guard;
    T prev = value;
    if constexpr (std::is_integral_v<T>) {
      using U = std::make_unsigned_t<T>;
      value = static_cast<T>(static_cast<U>(prev) - static_cast<U>(arg));
    } else {
      value -= arg;
    }
    return prev;
  }
  T fetch_and(T arg, Order = defaultOrder) noexcept {
    AtomicGuard guard;
    T prev = value;
    value &= arg;
    return prev;
  }
  T fetch_or(T arg, Order = defaultOrder) noexcept {
    AtomicGuard guard;
    T prev = value;
    value |= arg;
    return prev;
  }
  T fetch_xor(T arg, Order = defaultOrder) noexcept {
    AtomicGuard guard;
    T prev = value;
    value ^= arg;
    return prev;
  }

  operator T() const noexcept { return load(); }
  T operator=(T val) noexcept {
    store(val);
    return val;
  }
  AtomicFallback(const AtomicFallback&)            = delete;
  AtomicFallback& operator=(const AtomicFallback&) = delete;
private:
  T value;
};
#if FD_HAS_STD_ATOMIC
template <typename T> using Atomic = typename std::conditional<std::atomic<T>::is_always_lock_free, std::atomic<T>, AtomicFallback<T>>::type;
#else
template <typename T> using Atomic = AtomicFallback<T>;
#endif
} // namespace Fd
#endif // __cplusplus

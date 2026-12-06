#pragma once
#include "Drv.h"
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
#include <type_traits>
#endif
namespace Fd {
class AtomicGuard {
public:
  AtomicGuard() noexcept : state(FdDrv_AtomicStart()) {}
  ~AtomicGuard() noexcept { FdDrv_AtomicEnd(state); }
  AtomicGuard(const AtomicGuard&)            = delete;
  AtomicGuard& operator=(const AtomicGuard&) = delete;
private:
  const decltype(FdDrv_AtomicStart()) state;
};
template <typename T> class AtomicFallback {
public:
  constexpr AtomicFallback(T val = T{}) noexcept : value(val) {}
  T load() const noexcept {
    AtomicGuard guard;
    return value;
  }
  void store(T val) noexcept {
    AtomicGuard guard;
    value = val;
  }
  T exchange(T val) noexcept {
    AtomicGuard guard;
    T           prev = value;
    value            = val;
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
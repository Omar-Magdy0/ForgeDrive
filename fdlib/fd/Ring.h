#pragma once
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
#include "Atomic.h"
#include <etl/span.h>
#include <stdlib.h>

class UnitTest;
namespace Fd {
// N counts physical slots. One slot remains unused to distinguish full from empty.
// Omit N for caller-owned storage or when accepting either form by reference.
template <typename T, bool Fast, size_t N = etl::dynamic_extent> class BasicRing;
template <typename T, size_t N = etl::dynamic_extent> using Ring = BasicRing<T, false, N>;
template <typename T, size_t N = etl::dynamic_extent> using RingFast = BasicRing<T, true, N>;

// ISR sharing requires one non-reentrant producer and one non-reentrant consumer.
// Only the producer writes head_ and only the consumer writes tail_. Publishing
// a cursor after the payload access lets the other side read or reuse the slot.
// Element operations performed in an ISR must themselves be ISR-safe.
// Use BasicRing<T, Fast>& in consumers that support either wrapping mode.
template <typename T, bool Fast> class BasicRing<T, Fast, etl::dynamic_extent> {
  friend UnitTest;
  size_t          capacity_; // Usable capacity, also the mask for power-of-two storage.
  Atomic<size_t>  head_{0};
  Atomic<size_t>  tail_{0};
  T*              buffer_;

  size_t Increment(size_t index, size_t amount = 1) const {
    index += amount;
    if constexpr (Fast) return index & capacity_;
    if (index > capacity_) index -= capacity_ + 1;
    return index;
  }
  size_t Distance(size_t from, size_t to) const {
    if constexpr (Fast) return (to - from) & capacity_;
    return to >= from ? to - from : capacity_ + 1 - from + to;
  }
public:
  static constexpr bool IsPowerOfTwo(size_t x) { return x && ((x & (x - 1)) == 0); }
  static constexpr bool ValidSize(size_t slots) { return Fast ? IsPowerOfTwo(slots) : slots > 1; }

  // The caller must keep the elements alive for the lifetime of the ring.
  BasicRing(T* buffer, size_t slots) : capacity_(slots - 1), buffer_(buffer) {
    // Invalid storage must fail even when assertions are disabled.
    if (!buffer || !ValidSize(slots)) abort();
  }
  BasicRing(etl::span<T> buffer) : BasicRing(buffer.data(), buffer.size()) {}
  template <size_t N> BasicRing(etl::span<T, N> buffer) : BasicRing(buffer.data(), N) {
    static_assert(ValidSize(N), "Ring requires at least two slots, or a nonzero power of two for RingFast");
  }
  template <size_t N> BasicRing(T (&buffer)[N]) : BasicRing(etl::span<T, N>(buffer)) {}

  // Copying the control block would leave independent indices for the same storage.
  BasicRing(const BasicRing&) = delete;
  BasicRing& operator=(const BasicRing&) = delete;

  // Push element - ISR safe (single producer)
  // Returns false if full
  bool Push(const T& item) {
    const size_t head = Head();
    const size_t next = Increment(head);
    if (next == Tail()) return false;
    buffer_[head] = item;
    head_.store(next);
    return true;
  }
  // The producer must have established space (e.g. via Free()).
  void PushFast(const T& item) {
    const size_t head = Head();
    buffer_[head] = item;
    head_.store(Increment(head));
  }
  // Consumer operations
  bool Pop(T& item) {
    const size_t tail = Tail();
    if (Head() == tail) return false;
    item = buffer_[tail];
    tail_.store(Increment(tail));
    return true;
  }
  bool Peek(T& item) {
    const size_t tail = Tail();
    if (Head() == tail) return false;
    item = buffer_[tail];
    return true;
  }
  // An absolute index may refer to an uncommitted producer reservation.
  bool Peek(T& item, size_t idx) const {
    size_t distance;
    if (!DistanceFromTail(idx, distance)) return false;
    item = buffer_[idx];
    return true;
  }
  bool Advance(size_t n) {
    const size_t tail = Tail();
    if (n > Distance(tail, Head())) return false;
    tail_.store(Increment(tail, n));
    return true;
  }
  // Find distance from tail to an absolute buffer index.
  //
  // Returns false if idx is not currently part of the
  // valid FIFO contents.
  bool DistanceFromTail(size_t idx, size_t& distance) const {
    if (idx > capacity_) return false;
    const size_t tail = Tail();
    const size_t d = Distance(tail, idx);
    if (d >= Distance(tail, Head())) return false;
    distance = d;
    return true;
  }
  // Reset only while both sides are idle. A live consumer can use Advance(Size()).
  void Clear() {
    head_.store(0);
    tail_.store(0);
  }
  bool   Empty() const { return Head() == Tail(); }
  bool   Full() const { return Increment(Head()) == Tail(); }
  size_t Free() const { return Capacity() - Size(); }
  size_t Size() const { return Distance(Tail(), Head()); }
  size_t Capacity() const { return capacity_; }
  // One outstanding reservation per side. Finish accessing the spans before
  // committing at most the reserved count. Do not advance that side meanwhile.
  bool WriteReserve(size_t count, T** writeptr1, size_t* cont1, T** writeptr2, size_t* cont2) {
    const size_t head = Head();
    const size_t tail = Tail();
    if (count > Capacity() - Distance(tail, head)) {
      *writeptr1 = nullptr;
      *writeptr2 = nullptr;
      *cont1     = 0;
      *cont2     = 0;
      return false;
    }
    // The free-space check already accounts for the unused slot.
    const size_t cont_space = capacity_ + 1 - head;
    *writeptr1 = &buffer_[head];
    if (cont_space >= count) {
      *writeptr2 = nullptr;
      *cont1     = count;
      *cont2     = 0;
    } else {
      *writeptr2 = &buffer_[0];
      *cont1     = cont_space;
      *cont2     = count - cont_space;
    }
    return true;
  }
  void WriteCommit(size_t count) { head_.store(Increment(Head(), count)); }
  bool ReadReserve(T** readptr1, size_t* cont1, T** readptr2, size_t* cont2) {
    const size_t tail = Tail();
    const size_t cnt = Distance(tail, Head());
    if (cnt == 0) {
      *readptr1 = nullptr;
      *readptr2 = nullptr;
      *cont1    = 0;
      *cont2    = 0;
      return false;
    }
    const size_t cont_space = capacity_ + 1 - tail;
    *readptr1 = &buffer_[tail];
    if (cont_space >= cnt) {
      *readptr2 = nullptr;
      *cont1    = cnt;
      *cont2    = 0;
    } else {
      *readptr2 = &buffer_[0];
      *cont1    = cont_space;
      *cont2    = cnt - cont_space;
    }
    return true;
  }
  void   ReadCommit(size_t count) { tail_.store(Increment(Tail(), count)); }
  size_t Tail() const { return tail_.load(); }
  size_t Head() const { return head_.load(); }
};

namespace detail {
template <typename T, size_t N> struct RingStorage {
  T storage_[N];
};
} // namespace detail

// Base order keeps the elements alive throughout construction and destruction
// of the non-owning ring. The only additional state is the array itself.
template <typename T, bool Fast, size_t N>
class BasicRing : private detail::RingStorage<T, N>, public BasicRing<T, Fast> {
  static_assert(BasicRing<T, Fast>::ValidSize(N), "Ring requires at least two slots, or a nonzero power of two for RingFast");
public:
  BasicRing() : BasicRing<T, Fast>(this->storage_, N) {}
};
} // namespace Fd
#endif

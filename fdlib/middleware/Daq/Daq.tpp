#pragma once
#include <cstring>
namespace Daq {
template <const auto& Streams, size_t S, size_t Len> constexpr size_t StreamCodec<Streams, S, Len>::Widest() {
  size_t width = 2;
  for (size_t i = 0; i < N; ++i)
    if (Width(stream.channels[i].format) == 4) width = 4;
  return width;
}
template <const auto& Streams, size_t S, size_t Len> constexpr size_t StreamCodec<Streams, S, Len>::SyncSize() {
  size_t size = 11;
  for (size_t i = 0; i < N; ++i) {
    const auto& ch = stream.channels[i];
    if (ch.format == DaqFormat_Float32 && (sizeof(float) != 4 || !std::numeric_limits<float>::is_iec559)) return 0;
    if (ch.packing > DaqPacking_Simple16) return 0;
    if (ch.comp == DaqComp_None) continue;
    if (!Supports(ch.format, ch.comp)) return 0;
    size += Width(ch.format) * (ch.comp == DaqComp_Dod ? 2 : 1);
  }
  return size;
}
template <const auto& Streams, size_t S, size_t Len> bool StreamCodec<Streams, S, Len>::SetSampleRate(uint32_t hz) {
  if (!hz || Size() || batch.count) return false;
  sampleRate = hz;
  reseed     = true;
  return true;
}
template <const auto& Streams, size_t S, size_t Len> bool StreamCodec<Streams, S, Len>::Push(const Sample& sample, uint32_t counter) {
  const auto h    = head.load(std::memory_order_relaxed);
  const auto next = Next(h);
  const auto t    = tail.load(std::memory_order_acquire);
  if (!Accept(next == t, counter)) return false;
  WriteSample(h, sample, std::make_index_sequence<N>{});
  counters[h] = counter;
  head.store(next, std::memory_order_release);
  return true;
}
template <const auto& Streams, size_t S, size_t Len> template <size_t... I> void StreamCodec<Streams, S, Len>::Seed(std::index_sequence<I...>) {
  auto seed = [&](auto index) {
    constexpr size_t i = decltype(index)::value;
    if constexpr (stream.channels[i].comp == DaqComp_Xor) {
      std::memcpy(&predictor[i].prev, &Channel<i>()[batch.i1], sizeof(uint32_t));
    } else if constexpr (stream.channels[i].comp != DaqComp_None) {
      predictor[i] = {static_cast<uint32_t>(Channel<i>()[batch.i1]) & (Width(stream.channels[i].format) == 2 ? UINT16_MAX : UINT32_MAX), 0};
    }
  };
  (seed(std::integral_constant<size_t, I>{}), ...);
}
template <const auto& Streams, size_t S, size_t Len> template <size_t... I> void StreamCodec<Streams, S, Len>::Encode(Payload& out, std::index_sequence<I...>) {
  auto encode = [&](auto index) {
    constexpr size_t i  = decltype(index)::value;
    constexpr auto&  ch = stream.channels[i];
    SampleBlock(out, DaqMakeId(S, i), Channel<i>().data(), ch, predictor[i]);
  };
  ((batch.nextChannel == I && (encode(std::integral_constant<size_t, I>{}), true)) || ...);
}
template <const auto& Streams, size_t S, size_t Len> CodecEvent StreamCodec<Streams, S, Len>::Process(uint32_t now, Payload& out) {
  out.clear();
  const size_t target = Target(out.capacity(), Len - 1, Widest());
  if (!target || batch.count > target) return CodecEvent::Error;
  if (!batch.count) {
    BatchState snapshot;
    Reserve(snapshot.i1, snapshot.c1, snapshot.i2, snapshot.c2);
    // Only the reserved prefix is readable. A gap ends the current run even
    // when the producer has already filled the slots after it.
    const size_t available = snapshot.c1 + snapshot.c2;
    if (available) {
      snapshot.firstCounter = counters[snapshot.i1];
      size_t slot = snapshot.i1;
      for (size_t i = 1; i < available && i < target; ++i) {
        slot = Next(slot);
        if (counters[slot] == snapshot.firstCounter + uint32_t(i)) continue;
        snapshot.c1 = std::min(snapshot.c1, i);
        snapshot.c2 = i - snapshot.c1;
        snapshot.endsAtGap = true;
        break;
      }
    }
    switch (BeginBatch(snapshot, now, target, out.capacity(), SyncSize())) {
    case BatchAction::Wait: return CodecEvent::None;
    case BatchAction::Error: return CodecEvent::Error;
    case BatchAction::Sync:
      if (reseed) Seed(std::make_index_sequence<N>{});
      SyncBlock(out, DaqMakeId(S, 0), stream, predictor.data());
      return CodecEvent::FullFrame;
    case BatchAction::Samples: break;
    }
  }
  Encode(out, std::make_index_sequence<N>{});
  if (++batch.nextChannel == N) {
    Commit(batch.count);
    FinishBatch();
  }
  return CodecEvent::FullFrame;
}
} // namespace Daq

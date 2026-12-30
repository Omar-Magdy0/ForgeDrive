#include "Hall.h"
#include "SilTick.h"
//@% for inst in Hall.instances
//@% set prefix = "FdHall_" ~ inst.name ~ "_"
FdHallHandle /*@ inst.name @*/;
__attribute__((weak)) void /*@ prefix -@*/ OnCommutation() {}

uint8_t /*@ prefix -@*/ Read(FdHallHandle* h) {
  Fd::AtomicGuard guard;
  return h->state;
}

bool /*@ prefix -@*/ SetDelay(FdHallHandle* h, uint32_t delayUs) {
  if (delayUs > FdHall_MaxDelayUs) return false;
  Fd::AtomicGuard guard;
  h->delayUs = delayUs;
  return true;
}

static bool /*@ prefix -@*/ Parity(uint8_t state) {
  return (state ^ (state >> 1) ^ (state >> 2)) & 1;
}

void /*@ prefix -@*/ ChangeEvent(FdHallHandle* h, bool enable) {
  Fd::AtomicGuard guard;
  if (enable == h->enabled) return;
  h->enabled = enable;
  h->previous = h->state;
  h->captured = false;
//@% if inst.filterNs
  ++h->qualification;
//@% endif
  ++h->interval;
}

void /*@ prefix -@*/ Init(FdHallHandle* h) {
  Fd::AtomicGuard guard;
  /*@ prefix -@*/ ChangeEvent(h, false);
  h->delayUs = 0;
  /*@ prefix -@*/ ChangeEvent(h, true);
}

void /*@ prefix -@*/ Deinit(FdHallHandle* h) {
  /*@ prefix -@*/ ChangeEvent(h, false);
}

static void /*@ prefix -@*/ Capture(FdHallHandle* h) {
  auto& clock = SilTick::Instance();
  const auto now = clock.Now();
  const auto ticks = (now - h->lastNs) / 1000;
  const uint32_t elapsed = h->captured && ticks < 65536 ? uint32_t(ticks) : FdHall_UnknownInterval;
  h->captured = true;
  h->lastNs = now;
  const auto previous = h->previous;
  h->previous = h->state;
  const auto interval = ++h->interval;
  if (h->delayUs) {
    clock.RegisterEvent(h->delayUs * 1000U, [h, interval] {
      Fd::AtomicGuard guard;
      if (interval == h->interval) /*@ prefix -@*/ OnCommutation();
    });
  }
  /*@ prefix -@*/ OnChange(previous, h->state, elapsed);
}

bool /*@ prefix -@*/ Input(FdHallHandle* h, uint8_t state) {
  if (state > 7) return false;
  Fd::AtomicGuard guard;
  const bool changed = /*@ prefix -@*/ Parity(h->state ^ state);
  h->state = state;
  if (!h->enabled || !changed) return true;
//@% if inst.filterNs
  const auto qualification = ++h->qualification;
  if (!/*@ prefix -@*/ Parity(h->previous ^ state)) return true;
  SilTick::Instance().RegisterEvent(/*@ inst.filterNs @*/, [h, qualification] {
    Fd::AtomicGuard guard;
    if (qualification == h->qualification) /*@ prefix -@*/ Capture(h);
  });
//@% else
  /*@ prefix -@*/ Capture(h);
//@% endif
  return true;
}
//@% endfor

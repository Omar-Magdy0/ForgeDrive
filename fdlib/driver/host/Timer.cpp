#include "Timer.h"
#include "Atomic.h"
#include "SilTick.h"
//@% for inst in Timer.instances
//@% set prefix = "FdTimer_" ~ inst.name ~ "_"
//@% set instPrefix = inst.name ~ "_"
static bool     /*@ instPrefix -@*/ enabled;
static uint32_t /*@ instPrefix -@*/ freq = 1;
static uint64_t /*@ instPrefix -@*/ generation;

static void /*@ instPrefix -@*/ Schedule(uint64_t session) {
  SilTick::Instance().RegisterEvent(1'000'000'000 / /*@ instPrefix -@*/ freq, [session] {
    Fd::AtomicGuard guard;
    if (session != /*@ instPrefix -@*/ generation) return;
    /*@ prefix -@*/ OnPeriod();
    if (session == /*@ instPrefix -@*/ generation) /*@ instPrefix -@*/ Schedule(session);
  });
}
uint32_t /*@ prefix -@*/                  Init(FdTimerHandle* h, uint32_t freq) {
  return /*@ prefix -@*/ Frequency(h, freq);
}
uint32_t /*@ prefix -@*/ Frequency(FdTimerHandle* h, uint32_t freq) {
  if (freq == 0) return FdTimer_InvalidArgument;
  if (freq > 1000000000U) return FdTimer_OutOfRange;
  Fd::AtomicGuard guard;
  /*@ instPrefix -@*/ freq = freq;
  return 0;
}
uint32_t /*@ prefix -@*/ Enable(FdTimerHandle* h, bool en) {
  Fd::AtomicGuard guard;
  if (/*@ instPrefix -@*/ enabled == en) return 0;
  /*@ instPrefix -@*/ enabled = en;
  if (en) /*@ instPrefix -@*/ Schedule(/*@ instPrefix -@*/ generation);
  else ++/*@ instPrefix -@*/ generation;
  return 0;
}
FdTimerHandle /*@ inst.name @*/;
//@% endfor

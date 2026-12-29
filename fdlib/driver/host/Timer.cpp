#include "Timer.h"
#include "Atomic.h"
#include "SilTick.h"
//@% for inst in Timer.instances
//@% set apiPrefix = "FdTimer_" ~ inst.name ~ "_"
//@% set instancePrefix = inst.name ~ "_"
static bool     /*@ instancePrefix -@*/ enabled;
static uint32_t /*@ instancePrefix -@*/ freq = 1;
static uint64_t /*@ instancePrefix -@*/ generation;

static void /*@ instancePrefix -@*/ Schedule(uint64_t session) {
  SilTick::Instance().RegisterEvent(1'000'000'000 / /*@ instancePrefix -@*/ freq, [session] {
    Fd::AtomicGuard guard;
    if (session != /*@ instancePrefix -@*/ generation) return;
    /*@ apiPrefix -@*/ OnPeriod();
    if (session == /*@ instancePrefix -@*/ generation) /*@ instancePrefix -@*/ Schedule(session);
  });
}
uint32_t /*@ apiPrefix -@*/                  Init(FdTimerHandle* h, uint32_t freq) {
  return /*@ apiPrefix -@*/ Frequency(h, freq);
}
uint32_t /*@ apiPrefix -@*/ Frequency(FdTimerHandle* h, uint32_t freq) {
  if (freq == 0) return FdTimer_InvalidArgument;
  if (freq > 1000000000U) return FdTimer_OutOfRange;
  Fd::AtomicGuard guard;
  /*@ instancePrefix -@*/ freq = freq;
  return 0;
}
uint32_t /*@ apiPrefix -@*/ Enable(FdTimerHandle* h, bool en) {
  Fd::AtomicGuard guard;
  if (/*@ instancePrefix -@*/ enabled == en) return 0;
  /*@ instancePrefix -@*/ enabled = en;
  if (en) /*@ instancePrefix -@*/ Schedule(/*@ instancePrefix -@*/ generation);
  else ++/*@ instancePrefix -@*/ generation;
  return 0;
}
FdTimerHandle /*@ inst.name @*/;
//@% endfor

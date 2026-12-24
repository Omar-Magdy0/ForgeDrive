#include "Timer.h"
#include <atomic>
#include "SilTick.h"
#include "stdint.h"
//@% for inst in Timer.instances
//@% set prefix = "FdTimer_" ~ inst.name ~ "_"
//@% set instPrefix = inst.name ~ "_"
void /*@ instPrefix -@*/                  periodCB();
std::atomic<bool> /*@ instPrefix -@*/     enabled{false};
std::atomic<uint32_t> /*@ instPrefix -@*/ freq{1};
uint32_t /*@ prefix -@*/                  Init(FdTimerHandle* h, uint32_t freq) {
  /*@ instPrefix -@*/ freq = freq;
  return 0;
}
uint32_t /*@ prefix -@*/ Frequency(FdTimerHandle* h, uint32_t freq) {
  /*@ instPrefix -@*/ freq = freq;
  return 0;
}
uint32_t /*@ prefix -@*/ Enable(FdTimerHandle* h, bool en) {
  /*@ instPrefix -@*/ enabled = en;
  if (en) SilTick::Instance().RegisterEvent(1'000'000'000 / /*@ instPrefix -@*/ freq, /*@ instPrefix -@*/ periodCB);
  return 0;
}
FdTimerHandle /*@ inst.name @*/;
void /*@ instPrefix -@*/ periodCB() {
  if (/*@ instPrefix -@*/ enabled) {
    SilTick::Instance().RegisterEvent(1'000'000'000 / /*@ instPrefix -@*/ freq, /*@ instPrefix -@*/ periodCB);
  }
  /*@ prefix -@*/ OnPeriod();
}
//@% endfor

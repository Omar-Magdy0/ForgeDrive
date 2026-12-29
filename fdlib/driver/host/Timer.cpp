#include "Timer.h"
#include "Atomic.h"
#include "SilTick.h"
#include <algorithm>

namespace {
enum class Mode { Pwm, Capture, Compare };
struct ChannelState {
  unsigned number;
  Mode mode;
  bool inverted;
  unsigned divider;
  bool event;
  bool enabled = true;
  bool high = false;
  unsigned edges = 0;
  uint32_t value = 0;
};

struct TimerState {
  uint64_t generation = 0;
  uint64_t origin = 0;
  uint64_t period = 0;
  uint32_t stopped = 0;
  bool running = false;
  bool update = true;

  uint32_t Counter(uint64_t now) const {
    return running ? (now - origin) % period : stopped;
  }
};
}

//@% for inst in Timer.instances
//@% set apiPrefix = "FdTimer_" ~ inst.name ~ "_"
//@% set prefix = inst.name ~ "_"
static TimerState /*@ prefix -@*/ state;
static constexpr uint64_t /*@ prefix -@*/ tick = /*@ inst.prescaler + 1 @*/;
FdTimerHandle /*@ inst.name @*/;
//@% if inst.channels
static ChannelState /*@ prefix -@*/ channels[] = {
  //@% for ch in inst.channels
  {/*@ ch.channel @*/, Mode::/*@ ch.mode | capitalize @*/, /*@ ch.inverted | lower @*/, /*@ ch.divider @*/, /*@ ch.event | lower @*/},
  //@% endfor
};
static ChannelState* /*@ prefix -@*/ Find(unsigned number) {
  for (auto& ch : /*@ prefix -@*/ channels)
    if (ch.number == number) return &ch;
  return nullptr;
}
//@% endif

static void /*@ prefix -@*/ Schedule() {
  auto& state = /*@ prefix -@*/ state;
  const auto session = ++state.generation;
  if (!state.running) return;
  auto& clock = SilTick::Instance();
  const auto now = clock.Now();
  const auto count = state.Counter(now / /*@ prefix -@*/ tick);
  uint64_t delay = state.period - count;
  //@% if inst.channels
  for (const auto& ch : /*@ prefix -@*/ channels)
    if (ch.enabled && ch.event && ch.mode != Mode::Capture && ch.value > count && ch.value < state.period)
      delay = std::min(delay, uint64_t(ch.value - count));
  //@% endif
  const auto target = (now / /*@ prefix -@*/ tick + delay) * /*@ prefix -@*/ tick;
  clock.RegisterEvent(target - now, [session, target] {
    Fd::AtomicGuard guard;
    auto& state = /*@ prefix -@*/ state;
    if (session != state.generation) return;
    //@% if inst.channels
    const auto count = state.Counter(target / /*@ prefix -@*/ tick);
    //@% else
    state.origin = target / /*@ prefix -@*/ tick;
    const auto count = 0U;
    //@% endif
    if (!count && state.update) /*@ apiPrefix -@*/ OnPeriod();
    //@% if inst.channels
    for (const auto& ch : /*@ prefix -@*/ channels) {
      if (session != state.generation) return;
      if (ch.enabled && ch.event && ch.mode != Mode::Capture && ch.value == count)
        /*@ apiPrefix -@*/ OnChannel(ch.number);
    }
    //@% endif
    if (session == state.generation) /*@ prefix -@*/ Schedule();
  });
}

uint32_t /*@ apiPrefix -@*/ Frequency(FdTimerHandle* h, uint32_t freq) {
  if (!freq) return FdTimer_InvalidArgument;
  const auto period = 1'000'000'000ULL / /*@ prefix -@*/ tick / freq;
  if (!period) return FdTimer_OutOfRange;
  //@% if inst.channels
  if (period < 2) return FdTimer_OutOfRange;
  //@% endif
  Fd::AtomicGuard guard;
  auto& state = /*@ prefix -@*/ state;
  state.period = period;
  state.stopped = 0;
  //@% if inst.channels
  if (state.running) {
    state.origin = SilTick::Instance().Now() / /*@ prefix -@*/ tick;
    /*@ prefix -@*/ Schedule();
  }
  //@% endif
  return FdTimer_Ok;
}
uint32_t /*@ apiPrefix -@*/ Init(FdTimerHandle* h, uint32_t freq) {
  Fd::AtomicGuard guard;
  auto result = /*@ apiPrefix -@*/ Frequency(h, freq);
  if (result) return result;
  auto& state = /*@ prefix -@*/ state;
  state.running = false;
  state.update = /*@ inst["update"] | lower @*/;
  ++state.generation;
  //@% for ch in inst.channels
  /*@ prefix -@*/ channels[/*@ loop.index0 @*/] = {/*@ ch.channel @*/, Mode::/*@ ch.mode | capitalize @*/, /*@ ch.inverted | lower @*/, /*@ ch.divider @*/, /*@ ch.event | lower @*/};
  //@% endfor
  return FdTimer_Ok;
}
uint32_t /*@ apiPrefix -@*/ Enable(FdTimerHandle* h, bool en) {
  Fd::AtomicGuard guard;
  auto& state = /*@ prefix -@*/ state;
  if (!state.period) return FdTimer_InvalidArgument;
  if (state.running == en) return FdTimer_Ok;
  const auto now = SilTick::Instance().Now() / /*@ prefix -@*/ tick;
  //@% if not inst.channels
  if (en) state.stopped = 0;
  //@% endif
  if (en) state.origin = now - state.stopped;
  else state.stopped = state.Counter(now);
  state.running = en;
  /*@ prefix -@*/ Schedule();
  return FdTimer_Ok;
}
uint32_t /*@ apiPrefix -@*/ Counter(FdTimerHandle* h, uint32_t* value) {
  Fd::AtomicGuard guard;
  if (!value) return FdTimer_InvalidArgument;
  auto& state = /*@ prefix -@*/ state;
  *value = state.running ? state.Counter(SilTick::Instance().Now() / /*@ prefix -@*/ tick) : state.stopped;
  return FdTimer_Ok;
}
uint32_t /*@ apiPrefix -@*/ Reload(FdTimerHandle* h, uint32_t* value) {
  Fd::AtomicGuard guard;
  if (!value || !/*@ prefix -@*/ state.period) return FdTimer_InvalidArgument;
  *value = /*@ prefix -@*/ state.period - 1;
  return FdTimer_Ok;
}
uint32_t /*@ apiPrefix -@*/ SetCounter(FdTimerHandle* h, uint32_t value) {
  Fd::AtomicGuard guard;
  auto& state = /*@ prefix -@*/ state;
  if (value >= state.period) return FdTimer_OutOfRange;
  state.stopped = value;
  if (state.running) {
    state.origin = SilTick::Instance().Now() / /*@ prefix -@*/ tick - value;
    /*@ prefix -@*/ Schedule();
  }
  return FdTimer_Ok;
}
uint32_t /*@ apiPrefix -@*/ UpdateEvent(FdTimerHandle* h, bool en) {
  Fd::AtomicGuard guard;
  /*@ prefix -@*/ state.update = en;
  return FdTimer_Ok;
}
//@% for method, arg in [("Compare","uint32_t* value"), ("Capture","uint32_t* value"), ("SetCompare","uint32_t value"), ("Channel","bool en"), ("ChannelEvent","bool en"), ("Input","bool high"), ("Output","bool* high")]
uint32_t /*@ apiPrefix ~ method @*/(FdTimerHandle* h, unsigned int channel, /*@ arg @*/) {
  //@% if inst.channels
  Fd::AtomicGuard guard;
  auto* ch = /*@ prefix -@*/ Find(channel);
  if (!ch) return FdTimer_InvalidArgument;
  //@% if method == "Input"
  if (ch->mode != Mode::Capture) return FdTimer_InvalidArgument;
  if (ch->high == high) return FdTimer_Ok;
  ch->high = high;
  if (ch->enabled && high != ch->inverted && ++ch->edges == ch->divider) {
    ch->edges = 0;
    /*@ apiPrefix -@*/ Counter(h, &ch->value);
    if (ch->event) /*@ apiPrefix -@*/ OnChannel(channel);
  }
  //@% elif method == "Output"
  if (!high || ch->mode != Mode::Pwm) return FdTimer_InvalidArgument;
  uint32_t count;
  /*@ apiPrefix -@*/ Counter(h, &count);
  *high = ch->enabled && ((count < ch->value) != ch->inverted);
  //@% elif method == "Channel" or method == "ChannelEvent"
  //@% if method == "Channel"
  if (ch->enabled != en) ch->edges = 0;
  ch->enabled = en;
  //@% else
  ch->event = en;
  //@% endif
  if (ch->mode != Mode::Capture) /*@ prefix -@*/ Schedule();
  //@% elif method == "SetCompare"
  if (ch->mode == Mode::Capture) return FdTimer_InvalidArgument;
  if (value >= /*@ prefix -@*/ state.period) return FdTimer_OutOfRange;
  ch->value = value;
  /*@ prefix -@*/ Schedule();
  //@% else
  if (!value || (ch->mode == Mode::Capture) != /*@ (method == "Capture") | lower @*/) return FdTimer_InvalidArgument;
  *value = ch->value;
  //@% endif
  return FdTimer_Ok;
  //@% else
  return FdTimer_InvalidArgument;
  //@% endif
}
//@% endfor
//@% endfor

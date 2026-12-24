#include "Timer.h"
#include <atomic>
#include "SilTick.h"
#include "stdint.h"


{% for inst in timer.instances %}
void {{inst.name}}_periodCB();
std::atomic<bool> {{inst.name}}_enabled{false};
std::atomic<uint32_t> {{inst.name}}_freq{1};

uint32_t FdTimer_{{inst.name}}_Init(FdTimerHandle *h, uint32_t freq)
{
    {{inst.name}}_freq = freq;
    return 0;
}
uint32_t FdTimer_{{inst.name}}_Frequency(FdTimerHandle *h, uint32_t freq)
{
    {{inst.name}}_freq = freq;
    return 0;
}
uint32_t FdTimer_{{inst.name}}_Enable(FdTimerHandle *h, bool en)
{
    {{inst.name}}_enabled = en;
    if(en)SilTick::Instance().RegisterEvent(1'000'000'000/{{inst.name}}_freq, {{inst.name}}_periodCB);
    return 0;
}

FdTimerHandle {{inst.name}};
void {{inst.name}}_periodCB()
{
    if({{inst.name}}_enabled){
        SilTick::Instance().RegisterEvent(1'000'000'000/{{inst.name}}_freq, {{inst.name}}_periodCB);
    }
    FdTimer_{{inst.name}}_OnPeriod();
}

{% endfor %}

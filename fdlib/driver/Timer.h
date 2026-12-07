#pragma once
#include "Drv.h"

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct{
} FdTimerHandle;


{% for inst in timer.instances %}
uint32_t FdTimer_{{inst.name}}_Init(FdTimerHandle *h, uint32_t freq);
uint32_t FdTimer_{{inst.name}}_Frequency(FdTimerHandle *h, uint32_t freq);
static inline uint32_t FdTimer_{{ inst.name }}_PeriodNs(FdTimerHandle *h, uint32_t ns)
{
    if (ns == 0U)return 0;
    return FdTimer_{{ inst.name }}_Frequency(h, 1000000000U / ns);
}
uint32_t FdTimer_{{inst.name}}_Enable(FdTimerHandle *h, uint8_t en);

__attribute__((weak)) void FdTimer_{{inst.name}}_PeriodCallback(void);
__attribute__((weak)) void FdTimer_{{inst.name}}_ChannelCallback(uint8_t channelNum);
extern FdTimerHandle {{inst.name}};
{% endfor %}


#ifdef __cplusplus
}
#endif

{% from "gen/api.j2" import api, api_method %}

{% call(mode, inst) api("FdTimer", "Timer", timer.instances) %}
{{ api_method(mode, inst, "FdTimer", "Init", "uint32_t freq", ret="uint32_t") }}
{{ api_method(mode, inst, "FdTimer", "Frequency", "uint32_t freq", ret="uint32_t") }}
{{ api_method(mode, inst, "FdTimer", "PeriodNs", "uint32_t ns", ret="uint32_t") }}
{{ api_method(mode, inst, "FdTimer", "Enable", "uint8_t en", ret="uint32_t") }}
{% endcall %}
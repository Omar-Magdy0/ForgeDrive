#pragma once
#include "Drv.h"
#include "CRing.h"

#ifdef __cplusplus
extern "C" {
#endif

/** @brief USB Exchange handle state flags. */
typedef enum {
    FdUsbxchFlags_None        = 0x00,
    FdUsbxchFlags_Configured  = 0x01, /**< Bus is configured (SET_CONFIGURATION received) */
    FdUsbxchFlags_Suspended   = 0x02, /**< Bus is suspended */
    FdUsbxchFlags_TxBusy      = 0x04, /**< IN endpoint 1 transmit in progress */
} FdUsbxchFlags;

/**
 * @brief USB Exchange (Vendor Class Bulk) driver handle.
 * @details Manages 2 x IN and 2 x OUT bulk endpoints with ring-buffered 
 *          streaming. Designed for high-throughput data exchange between 
 *          host and device (DAQ, firmware update, etc.).
 */
typedef struct {
    volatile unsigned char flags;                  /**< State flags (FdUsbxchFlags) */
    /* --- TX buffers (device-to-host) --- */
    FdCRing tx;  /**< Ring buffer for EP1 transmit */
    size_t txToRelease;
    FdCRing rx;  /**< Ring buffer for EP1 receive */
    size_t rxToRelease;
} FdUsbxchHandle;

/* ---- Public API ---- */

{% for inst in usbxch.instances %}
void FdUsbxch_{{inst.name}}_Init(FdUsbxchHandle *h);
uint32_t FdUsbxch_{{inst.name}}_Write(FdUsbxchHandle *h, const unsigned char* data, uint32_t length);
uint32_t FdUsbxch_{{inst.name}}_WriteAvailable(FdUsbxchHandle *h);
uint32_t FdUsbxch_{{inst.name}}_Flush(FdUsbxchHandle *h);
uint32_t FdUsbxch_{{inst.name}}_Clear(FdUsbxchHandle *h);
uint32_t FdUsbxch_{{inst.name}}_Read(FdUsbxchHandle *h, unsigned char *data, uint32_t length);
bool FdUsbxch_{{inst.name}}_ReadReserve(FdUsbxchHandle *h, void** readptr1, uint16_t* cont1, void** readptr2, uint16_t* cont2);
bool FdUsbxch_{{inst.name}}_ReadCommit(FdUsbxchHandle *h, size_t len);
uint32_t FdUsbxch_{{inst.name}}_ReadAvailable(FdUsbxchHandle *h);
bool FdUsbxch_{{inst.name}}_Connected(FdUsbxchHandle *h);
void FdUsbxch_{{inst.name}}_Update(FdUsbxchHandle *h);
extern FdUsbxchHandle {{inst.name}};
{% endfor %}

#ifdef __cplusplus
}
#endif

//===== Api

{% from "gen/api.j2" import api, api_method %}

{% call(mode, inst) api("FdUsbxch", "Usbxch", usbxch.instances) %}
{{ api_method(mode, inst, "FdUsbxch", "Init") }}
{{ api_method(mode, inst, "FdUsbxch", "Write", "const unsigned char* data, uint32_t length", ret="uint32_t") }}
{{ api_method(mode, inst, "FdUsbxch", "WriteAvailable", ret="uint32_t") }}
{{ api_method(mode, inst, "FdUsbxch", "Flush", ret="uint32_t") }}
{{ api_method(mode, inst, "FdUsbxch", "Clear", ret="uint32_t") }}
{{ api_method(mode, inst, "FdUsbxch", "Read", "unsigned char* data, uint32_t length", ret="uint32_t") }}
{{ api_method(mode, inst, "FdUsbxch", "ReadReserve", "void** readptr1, uint16_t* cont1, void** readptr2, uint16_t* cont2", ret="bool") }}
{{ api_method(mode, inst, "FdUsbxch", "ReadCommit", "size_t len", ret="bool") }}
{{ api_method(mode, inst, "FdUsbxch", "ReadAvailable", ret="uint32_t") }}
{{ api_method(mode, inst, "FdUsbxch", "Connected", ret="bool") }}
{{ api_method(mode, inst, "FdUsbxch", "Update") }}
{% endcall %}


#pragma once
#include "Drv.h"
#include "CRing.h"
#ifdef __cplusplus
extern "C" {
#endif
/** @brief USB Exchange handle state flags. */
typedef enum {
  FdUsbxchFlags_None       = 0x00,
  FdUsbxchFlags_Configured = 0x01, /**< Bus is configured (SET_CONFIGURATION received) */
  FdUsbxchFlags_Suspended  = 0x02, /**< Bus is suspended */
  FdUsbxchFlags_TxBusy     = 0x04, /**< IN endpoint 1 transmit in progress */
} FdUsbxchFlags;
/**
 * @brief USB Exchange (Vendor Class Bulk) driver handle.
 * @details Manages 2 x IN and 2 x OUT bulk endpoints with ring-buffered
 *          streaming. Designed for high-throughput data exchange between
 *          host and device (DAQ, firmware update, etc.).
 */
typedef struct {
  volatile unsigned char flags; /**< State flags (FdUsbxchFlags) */
  /* --- TX buffers (device-to-host) --- */
  FdCRing tx; /**< Ring buffer for EP1 transmit */
  size_t  txToRelease;
  FdCRing rx; /**< Ring buffer for EP1 receive */
  size_t  rxToRelease;
} FdUsbxchHandle;
/* ---- Public API ---- */
//@% for inst in Usbxch.instances
//@% set apiPrefix = "FdUsbxch_" ~ inst.name ~ "_"
void /*@ apiPrefix -@*/     Init(FdUsbxchHandle* h);
uint32_t /*@ apiPrefix -@*/ Write(FdUsbxchHandle* h, const unsigned char* data, uint32_t length);
uint32_t /*@ apiPrefix -@*/ WriteAvailable(FdUsbxchHandle* h);
uint32_t /*@ apiPrefix -@*/ Flush(FdUsbxchHandle* h);
uint32_t /*@ apiPrefix -@*/ Clear(FdUsbxchHandle* h);
uint32_t /*@ apiPrefix -@*/ Read(FdUsbxchHandle* h, unsigned char* data, uint32_t length);
bool /*@ apiPrefix -@*/     ReadReserve(FdUsbxchHandle* h, void** readptr1, uint16_t* cont1, void** readptr2, uint16_t* cont2);
bool /*@ apiPrefix -@*/     ReadCommit(FdUsbxchHandle* h, size_t len);
uint32_t /*@ apiPrefix -@*/ ReadAvailable(FdUsbxchHandle* h);
bool /*@ apiPrefix -@*/     Connected(FdUsbxchHandle* h);
void /*@ apiPrefix -@*/     Update(FdUsbxchHandle* h);
extern FdUsbxchHandle /*@ inst.name @*/;
//@% endfor
#ifdef __cplusplus
}
#endif
//===== Api
//@% from "Gen/Api.j2" import EmitApi, EmitMethod
//@% call(mode, inst) EmitApi("FdUsbxch", "Usbxch", Usbxch.instances)
/*@ EmitMethod(mode, inst, "FdUsbxch", "Init") @*/
/*@ EmitMethod(mode, inst, "FdUsbxch", "Write", "const unsigned char* data, uint32_t length", ret="uint32_t") @*/
/*@ EmitMethod(mode, inst, "FdUsbxch", "WriteAvailable", ret="uint32_t") @*/
/*@ EmitMethod(mode, inst, "FdUsbxch", "Flush", ret="uint32_t") @*/
/*@ EmitMethod(mode, inst, "FdUsbxch", "Clear", ret="uint32_t") @*/
/*@ EmitMethod(mode, inst, "FdUsbxch", "Read", "unsigned char* data, uint32_t length", ret="uint32_t") @*/
/*@ EmitMethod(mode, inst, "FdUsbxch", "ReadReserve", "void** readptr1, uint16_t* cont1, void** readptr2, uint16_t* cont2", ret="bool") @*/
/*@ EmitMethod(mode, inst, "FdUsbxch", "ReadCommit", "size_t len", ret="bool") @*/
/*@ EmitMethod(mode, inst, "FdUsbxch", "ReadAvailable", ret="uint32_t") @*/
/*@ EmitMethod(mode, inst, "FdUsbxch", "Connected", ret="bool") @*/
/*@ EmitMethod(mode, inst, "FdUsbxch", "Update") @*/
//@% endcall

#pragma once
#include "Drv.h"
#include "CRing.h"
#include <string.h>
#ifdef __cplusplus
extern "C" {
#endif
typedef struct {
  FdCRing     rx, tx;
  uint16_t    rxReserved, txReserved;
  FdAtomicU32 errors;
  void (*kick)(void);
} FdUartHandle;
//@% for inst in Uart.instances
//@% set prefix = "FdUart_" ~ inst.name ~ "_"
extern FdUartHandle /*@ inst.name @*/;
bool /*@ prefix -@*/ Init(FdUartHandle* h);
void /*@ prefix -@*/ Deinit(FdUartHandle* h);
void /*@ prefix -@*/ Update(FdUartHandle* h);
//@% endfor
static inline uint32_t FdUartHandle_Flush(FdUartHandle* h) {
  h->kick();
  return FdCRing_Size(&h->tx) != 0;
}
static inline uint32_t FdUartHandle_WriteAvailable(FdUartHandle* h) {
  return FdCRing_Free(&h->tx);
}
static inline uint32_t FdUartHandle_ReadAvailable(FdUartHandle* h) {
  return FdCRing_Size(&h->rx);
}
static inline bool FdUartHandle_ReadReserve(FdUartHandle* h, void** first, uint16_t* a, void** second, uint16_t* b) {
  if (h->rxReserved || !FdCRing_ReadReserve(&h->rx, first, a, second, b)) return false;
  h->rxReserved = *a + *b;
  return h->rxReserved != 0;
}
static inline bool FdUartHandle_ReadCommit(FdUartHandle* h, size_t len) {
  if (!h->rxReserved || len > h->rxReserved) return false;
  FdCRing_ReadCommit(&h->rx, (uint16_t)len);
  h->rxReserved = 0;
  return true;
}
static inline bool FdUartHandle_WriteReserve(FdUartHandle* h, uint16_t count, void** first, uint16_t* a, void** second, uint16_t* b) {
  if (!count || h->txReserved || !FdCRing_WriteReserve(&h->tx, count, first, a, second, b)) return false;
  h->txReserved = count;
  return true;
}
static inline bool FdUartHandle_WriteCommit(FdUartHandle* h, size_t len) {
  if (!h->txReserved || len > h->txReserved) return false;
  FdCRing_WriteCommit(&h->tx, (uint16_t)len);
  h->txReserved = 0;
  if (len) h->kick();
  return true;
}
static inline uint32_t FdUartHandle_Errors(FdUartHandle* h) {
  return FdAtomicU32_Load(&h->errors);
}
static inline uint32_t FdUartHandle_Write(FdUartHandle* h, const unsigned char* data, uint32_t length) {
  void *   first, *second;
  uint16_t a, b;
  if (length > UINT16_MAX || !FdUartHandle_WriteReserve(h, (uint16_t)length, &first, &a, &second, &b)) return 0;
  memcpy(first, data, a);
  if (b) memcpy(second, data + a, b);
  FdUartHandle_WriteCommit(h, length);
  return length;
}
static inline uint32_t FdUartHandle_Read(FdUartHandle* h, unsigned char* data, uint32_t length) {
  void *   first, *second;
  uint16_t a, b;
  if (!length || !FdUartHandle_ReadReserve(h, &first, &a, &second, &b)) return 0;
  if (length > a + b) length = a + b;
  if (a > length) a = length;
  memcpy(data, first, a);
  if (length > a) memcpy(data + a, second, length - a);
  FdUartHandle_ReadCommit(h, length);
  return length;
}
#ifdef __cplusplus
}
#endif
//===== Api
//@% from "Gen/Api.j2" import EmitApi, EmitMethod
//@% call(mode, inst) EmitApi("FdUart", "Uart", Uart.instances)
/*@ EmitMethod(mode, inst, "FdUart", "Init", "", ret="bool") @*/
/*@ EmitMethod(mode, inst, "FdUart", "Deinit", "", ret="void") @*/
/*@ EmitMethod(mode, inst, "FdUart", "Update", "", ret="void") @*/
/*@ EmitMethod(mode, inst, "FdUart", "Flush", "", ret="uint32_t", kind="shared") @*/
/*@ EmitMethod(mode, inst, "FdUart", "WriteAvailable", "", ret="uint32_t", kind="shared") @*/
/*@ EmitMethod(mode, inst, "FdUart", "ReadAvailable", "", ret="uint32_t", kind="shared") @*/
/*@ EmitMethod(mode, inst, "FdUart", "Write", "const unsigned char* data, uint32_t length", ret="uint32_t", kind="shared") @*/
/*@ EmitMethod(mode, inst, "FdUart", "Read", "unsigned char* data, uint32_t length", ret="uint32_t", kind="shared") @*/
/*@ EmitMethod(mode, inst, "FdUart", "ReadReserve", "void** first, uint16_t* a, void** second, uint16_t* b", ret="bool", kind="shared") @*/
/*@ EmitMethod(mode, inst, "FdUart", "ReadCommit", "size_t len", ret="bool", kind="shared") @*/
/*@ EmitMethod(mode, inst, "FdUart", "WriteReserve", "uint16_t count, void** first, uint16_t* a, void** second, uint16_t* b", ret="bool", kind="shared") @*/
/*@ EmitMethod(mode, inst, "FdUart", "WriteCommit", "size_t len", ret="bool", kind="shared") @*/
/*@ EmitMethod(mode, inst, "FdUart", "Errors", "", ret="uint32_t", kind="shared") @*/
//@% endcall

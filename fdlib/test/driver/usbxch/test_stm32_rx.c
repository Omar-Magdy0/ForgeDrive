#include "Usbxch.h"
#include "usbd_core.h"
#include "usbd_xch.h"
#include <assert.h>
#include <string.h>

// Exercise the generated driver and the real XCH class with a packet-sized LL endpoint.
static USBD_HandleTypeDef* device;
static uint8_t*            armed;
static uint32_t            received;
USBD_DescriptorsTypeDef    XCH_Desc;
static bool                masked;

FdDrvAtomicState FdDrv_AtomicStart(void) {
  bool previous = masked;
  masked = true;
  return previous;
}
void FdDrv_AtomicEnd(FdDrvAtomicState previous) { masked = previous; }

USBD_StatusTypeDef USBD_Init(USBD_HandleTypeDef* dev, USBD_DescriptorsTypeDef* desc, uint8_t id) {
  device = dev;
  return USBD_OK;
}
USBD_StatusTypeDef USBD_RegisterClass(USBD_HandleTypeDef* dev, USBD_ClassTypeDef* cls) { return USBD_OK; }
USBD_StatusTypeDef USBD_Start(USBD_HandleTypeDef* dev) { return USBD_OK; }
USBD_StatusTypeDef USBD_LL_OpenEP(USBD_HandleTypeDef* dev, uint8_t ep, uint8_t type, uint16_t size) { return USBD_OK; }
USBD_StatusTypeDef USBD_LL_CloseEP(USBD_HandleTypeDef* dev, uint8_t ep) {
  if (ep == XCH_OUT_EP) armed = NULL;
  return USBD_OK;
}
USBD_StatusTypeDef USBD_LL_Transmit(USBD_HandleTypeDef* dev, uint8_t ep, uint8_t* data, uint32_t size) { return USBD_OK; }
USBD_StatusTypeDef USBD_CtlSendData(USBD_HandleTypeDef* dev, uint8_t* data, uint32_t size) { return USBD_OK; }
void USBD_CtlError(USBD_HandleTypeDef* dev, USBD_SetupReqTypedef* request) { assert(false); }
void Error_Handler(void) { assert(false); }
USBD_StatusTypeDef USBD_LL_PrepareReceive(USBD_HandleTypeDef* dev, uint8_t ep, uint8_t* data, uint32_t size) {
  assert(masked && ep == XCH_OUT_EP && data && size == XCH_OUT_MPS && !armed);
  armed = data;
  return USBD_OK;
}
uint32_t USBD_LL_GetRxDataSize(USBD_HandleTypeDef* dev, uint8_t ep) { return received; }

static void Send(const uint8_t* bytes, uint32_t size) {
  assert(armed && size <= XCH_OUT_MPS);
  memcpy(armed, bytes, size);
  armed = NULL;
  received = size;
  masked = true;
  assert(USBD_XCH.DataOut(device, XCH_OUT_EP) == USBD_OK);
  masked = false;
}

int main(void) {
  uint8_t input[192], output[128];
  for (unsigned i = 0; i < sizeof(input); ++i) input[i] = (uint8_t)i;
  FdUsbxch_Io_Init(&Io);
  masked = true;
  assert(USBD_XCH.Init(device, 1) == USBD_OK);
  masked = false;
  Send(input, 0);
  Send(input, 63);
  Send(input + 63, 64);
  assert(!armed && FdUsbxch_Io_ReadAvailable(&Io) == 127);
  FdUsbxch_Io_Update(&Io);
  assert(!armed);
  void *first, *second;
  uint16_t a, b;
  assert(FdUsbxch_Io_ReadReserve(&Io, &first, &a, &second, &b));
  assert(a == 127 && !b && !memcmp(first, input, a));
  assert(FdUsbxch_Io_ReadCommit(&Io, 63) && !armed);
  assert(FdUsbxch_Io_ReadCommit(&Io, 1) && armed);
  FdUsbxch_Io_Update(&Io);
  // Only one byte remains before wrap. A full packet must still fit.
  Send(input + 127, 64);
  assert(!armed && FdUsbxch_Io_Read(&Io, output, sizeof(output)) == 127);
  assert(!memcmp(output, input + 64, 127) && armed);
  Send(input, 64);
  assert(!armed);
  FdUsbxch_Io_Clear(&Io);
  assert(armed);
  FdUsbxch_Io_Clear(&Io);
  assert(USBD_XCH.DeInit(device, 1) == USBD_OK);
  FdUsbxch_Io_Update(&Io);
  assert(!armed);
  masked = true;
  assert(USBD_XCH.Init(device, 1) == USBD_OK && armed);
}

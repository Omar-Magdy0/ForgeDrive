#include "Dvp.h"
#include "Usbxch.h"
bool Io_Init() {
  FdUsbxchInst_Init(Io);
  return true;
}
void   Io_Flush() { FdUsbxchInst_Flush(Io); }
size_t Io_Available() { return FdUsbxchInst_Connected(Io) ? FdUsbxchInst_ReadAvailable(Io) : 0; }
size_t Io_Write(const void* data, size_t size) {
  if (!FdUsbxchInst_Connected(Io)) return 0;
  size_t space = FdUsbxchInst_WriteAvailable(Io);
  if (size > space) size = space;
  return size ? FdUsbxchInst_Write(Io, static_cast<const unsigned char*>(data), size) : 0;
}
size_t Io_Read(void* data, size_t size) {
  FdUsbxchInst_Update(Io);
  if (!FdUsbxchInst_Connected(Io)) return 0;
  if (size > UINT16_MAX) size = UINT16_MAX;
  return size ? FdUsbxchInst_Read(Io, static_cast<unsigned char*>(data), size) : 0;
}

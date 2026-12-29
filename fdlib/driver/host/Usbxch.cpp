#include "Usbxch.h"
#include "SilServer.h"
#include <algorithm>
#include <cstring>
#include <iostream>

// Leave excess bytes in TCP until the reader frees space.
static void Receive(FdCRing& rx) {
  const uint16_t space = FdCRing_Free(&rx);
  if (!space) return;
  void *first, *second;
  uint16_t a, b;
  if (!FdCRing_WriteReserve(&rx, space, &first, &a, &second, &b)) return;
  auto& server = SilServer::Instance();
  asio::error_code ec;
  size_t received = server.Read(SilServerPort_Usbxch, static_cast<uint8_t*>(first), a, ec);
  if (received == a && b)
    received += server.Read(SilServerPort_Usbxch, static_cast<uint8_t*>(second), b, ec);
  FdCRing_WriteCommit(&rx, static_cast<uint16_t>(received));
}
//@% for inst in Usbxch.instances
//@% set apiPrefix = "FdUsbxch_" ~ inst.name ~ "_"
//@% set instancePrefix = inst.name ~ "_"
FdUsbxchHandle /*@ inst.name @*/;
static uint8_t /*@ instancePrefix -@*/ rxBuf[/*@ inst.rxBufSz @*/];
static_assert(sizeof(/*@ instancePrefix -@*/ rxBuf) >= 2 && sizeof(/*@ instancePrefix -@*/ rxBuf) <= UINT16_MAX);
void /*@ apiPrefix -@*/ Init(FdUsbxchHandle* h) {
  FdCRing_Init(&h->rx, /*@ instancePrefix -@*/ rxBuf, sizeof(/*@ instancePrefix -@*/ rxBuf));
  SilServer& server = SilServer::Instance();
  auto       suc    = server.RegisterPort(SilServerPort_Usbxch);
  if (!suc) {
    std::cerr << "[SIL Server] USBXCH PORT init fail" << std::endl;
  } else {
    std::cout << "[SIL Server] USBXCH PORT INITIALIZED" << std::endl;
  }
}
uint32_t /*@ apiPrefix -@*/ Write(FdUsbxchHandle* h, const unsigned char* data, uint32_t length) {
  SilServer& server  = SilServer::Instance();
  size_t     written = 0;
  server.Write(SilServerPort_Usbxch, data, length, written);
  return written;
}
uint32_t /*@ apiPrefix -@*/ Read(FdUsbxchHandle* h, unsigned char* data, uint32_t length) {
  if (!length) return 0;
  void *first, *second;
  uint16_t a, b;
  if (!/*@ apiPrefix -@*/ ReadReserve(h, &first, &a, &second, &b)) return 0;
  const uint32_t total = std::min<uint32_t>(length, a + b);
  const uint32_t copied = std::min<uint32_t>(total, a);
  std::memcpy(data, first, copied);
  if (total > copied) std::memcpy(data + copied, second, total - copied);
  FdCRing_ReadCommit(&h->rx, static_cast<uint16_t>(total));
  return total;
}
bool /*@ apiPrefix -@*/ Connected(FdUsbxchHandle* h) {
  SilServer& server = SilServer::Instance();
  return server.Connected(SilServerPort_Usbxch);
}
void /*@ apiPrefix -@*/ Update(FdUsbxchHandle* h) {
  Receive(h->rx);
}
uint32_t /*@ apiPrefix -@*/ WriteAvailable(FdUsbxchHandle* h) {
  (void)h;
  return UINT32_MAX;
}
uint32_t /*@ apiPrefix -@*/ Flush(FdUsbxchHandle* h) {
  (void)h;
  return 0;
}
uint32_t /*@ apiPrefix -@*/ ReadAvailable(FdUsbxchHandle* h) {
  Receive(h->rx);
  return FdCRing_Size(&h->rx);
}
uint32_t /*@ apiPrefix -@*/ Clear(FdUsbxchHandle* h) {
  FdCRing_Clear(&h->rx);
  // Discard only the socket backlog observed at entry, even under sustained input.
  auto& server = SilServer::Instance();
  size_t remaining = server.ReadAvailable(SilServerPort_Usbxch);
  asio::error_code ec;
  while (remaining) {
    const size_t count = server.Read(SilServerPort_Usbxch, h->rx.buffer, std::min<size_t>(remaining, h->rx.capacity), ec);
    if (!count) break;
    remaining -= count;
  }
  return 0;
}
bool /*@ apiPrefix -@*/ ReadReserve(FdUsbxchHandle* h,
                                 void**          readptr1,
                                 uint16_t*       cont1,
                                 void**          readptr2,
                                 uint16_t*       cont2) {
  Receive(h->rx);
  return FdCRing_ReadReserve(&h->rx, readptr1, cont1, readptr2, cont2);
}
bool /*@ apiPrefix -@*/ ReadCommit(FdUsbxchHandle* h, size_t len) {
  if (len > FdCRing_Size(&h->rx)) return false;
  FdCRing_ReadCommit(&h->rx, static_cast<uint16_t>(len));
  return true;
}
//@% endfor

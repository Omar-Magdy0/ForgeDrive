#include "Usbxch.h"
#include "SilServer.h"
#include <stdio.h>
#include <algorithm>
#include <cstdlib>
#include <iostream>
#include <vector>
//@% for inst in Usbxch.instances
//@% set prefix = "FdUsbxch_" ~ inst.name ~ "_"
//@% set instPrefix = inst.name ~ "_"
FdUsbxchHandle /*@ inst.name @*/;
std::vector<uint8_t> /*@ instPrefix -@*/ rxring_mock1;
std::vector<uint8_t> /*@ instPrefix -@*/ rxring_mock2;
void /*@ prefix -@*/                     Init(FdUsbxchHandle* h) {
  SilServer& server = SilServer::Instance();
  auto       suc    = server.RegisterPort(SilServerPort_Usbxch);
  if (!suc) {
    std::cerr << "[SIL Server] USBXCH PORT init fail" << std::endl;
  } else {
    std::cout << "[SIL Server] USBXCH PORT INITIALIZED" << std::endl;
  }
}
uint32_t /*@ prefix -@*/ Write(FdUsbxchHandle* h, const unsigned char* data, uint32_t length) {
  SilServer& server  = SilServer::Instance();
  size_t     written = 0;
  server.Write(SilServerPort_Usbxch, data, length, written);
  return written;
}
uint32_t /*@ prefix -@*/ Read(FdUsbxchHandle* h, unsigned char* data, uint32_t length) {
  SilServer&       server = SilServer::Instance();
  asio::error_code ec;
  return server.Read(SilServerPort_Usbxch, data, length, ec);
}
bool /*@ prefix -@*/ Connected(FdUsbxchHandle* h) {
  SilServer& server = SilServer::Instance();
  return server.Connected(SilServerPort_Usbxch);
}
void /*@ prefix -@*/ Update(FdUsbxchHandle* h) {
  (void)h;
}
uint32_t /*@ prefix -@*/ WriteAvailable(FdUsbxchHandle* h) {
  (void)h;
  return UINT32_MAX;
}
uint32_t /*@ prefix -@*/ Flush(FdUsbxchHandle* h) {
  (void)h;
  return 0;
}
uint32_t /*@ prefix -@*/ ReadAvailable(FdUsbxchHandle* h) {
  SilServer& server = SilServer::Instance();
  return server.ReadAvailable(SilServerPort_Usbxch);
}
uint32_t /*@ prefix -@*/ Clear(FdUsbxchHandle* h) {
  (void)h;
  return 0;
}
bool /*@ prefix -@*/ ReadReserve(FdUsbxchHandle* h,
                                 void**          readptr1,
                                 uint16_t*       cont1,
                                 void**          readptr2,
                                 uint16_t*       cont2) {
  (void)h;
  SilServer& server    = SilServer::Instance();
  size_t     available = server.ReadAvailable(SilServerPort_Usbxch);
  if (!available)
    return false;
  std::vector<uint8_t> incoming(available);
  asio::error_code     ec;
  size_t               received = server.Read(SilServerPort_Usbxch, incoming.data(), available, ec);
  if (ec || !received)
    return false;
  auto split1 = std::rand() % (received + 1);
  auto split2 = received - split1;
  /*@ instPrefix -@*/ rxring_mock1.assign(incoming.begin(), incoming.begin() + split1);
  /*@ instPrefix -@*/ rxring_mock2.assign(incoming.begin() + split1, incoming.begin() + received);
  *readptr1 = /*@ instPrefix -@*/ rxring_mock1.data();
  *readptr2 = /*@ instPrefix -@*/ rxring_mock2.data();
  *cont1    = static_cast<uint16_t>(split1);
  *cont2    = static_cast<uint16_t>(split2);
  return true;
}
bool /*@ prefix -@*/ ReadCommit(FdUsbxchHandle* h, size_t len) {
  (void)h;
  size_t total = /*@ instPrefix -@*/ rxring_mock1.size() + /*@ instPrefix -@*/ rxring_mock2.size();
  if (len > total)
    return false;
  size_t consume1 = std::min(len, /*@ instPrefix -@*/ rxring_mock1.size());
  size_t consume2 = len - consume1;
  /*@ instPrefix -@*/ rxring_mock1.erase(/*@ instPrefix -@*/ rxring_mock1.begin(),
                                         /*@ instPrefix -@*/ rxring_mock1.begin() + consume1);
  /*@ instPrefix -@*/ rxring_mock2.erase(/*@ instPrefix -@*/ rxring_mock2.begin(),
                                         /*@ instPrefix -@*/ rxring_mock2.begin() + consume2);
  return true;
}
//@% endfor
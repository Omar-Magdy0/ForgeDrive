#include "Uart.h"
#include "SilServer.h"
static void Transfer(SilServer::PolledPort& port, FdUartHandle& h) {
  if (!port.Poll()) return;
  void *           first, *second;
  uint16_t         a, b;
  asio::error_code ec;
  if (FdCRing_Size(&h.tx)) {
    FdCRing_ReadReserve(&h.tx, &first, &a, &second, &b);
    const auto sent = port.socket.write_some(asio::buffer(first, a), ec);
    FdCRing_ReadCommit(&h.tx, static_cast<uint16_t>(sent));
    port.Check(ec);
    if (!port.socket.is_open()) return;
  }
  const auto space = FdCRing_Free(&h.rx);
  if (space) {
    FdCRing_WriteReserve(&h.rx, space, &first, &a, &second, &b);
    const auto received = port.socket.read_some(asio::buffer(first, a), ec);
    FdCRing_WriteCommit(&h.rx, static_cast<uint16_t>(received));
    port.Check(ec);
  }
}
//@% for inst in Uart.instances
//@% set prefix = "FdUart_" ~ inst.name ~ "_"
FdUartHandle /*@ inst.name @*/;
static SilServer::PolledPort /*@ prefix -@*/ port;
static unsigned char /*@ prefix -@*/         tx[/*@ inst.txBufSz @*/], /*@ prefix -@*/ rx[/*@ inst.rxBufSz @*/];
static void /*@ prefix -@*/                  kick() {
  Transfer(/*@ prefix -@*/ port, /*@ inst.name @*/);
}
bool /*@ prefix -@*/ Init(FdUartHandle* h) {
  if (!/*@ prefix -@*/ port.Open(/*@ inst.port @*/)) return false;
  FdCRing_Init(&h->tx, /*@ prefix -@*/ tx, sizeof(/*@ prefix -@*/ tx));
  FdCRing_Init(&h->rx, /*@ prefix -@*/ rx, sizeof(/*@ prefix -@*/ rx));
  h->rxReserved = h->txReserved = 0;
  FdAtomicU32_Store(&h->errors, 0);
  h->kick = /*@ prefix -@*/ kick;
  return true;
}
void /*@ prefix -@*/ Deinit(FdUartHandle* h) {
  /*@ prefix -@*/ port.Close();
  h->kick = nullptr;
}
void /*@ prefix -@*/ Update(FdUartHandle* h) {
  Transfer(/*@ prefix -@*/ port, *h);
}
//@% endfor

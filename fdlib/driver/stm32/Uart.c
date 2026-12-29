#include "Uart.h"
#include "System.h"
#include "DrvAtomic.h"
#include "stm32/*@ device.family @*/xx_ll_dma.h"
// Only enable IDLE when acknowledgement leaves the DMA receive register untouched.
#if defined(USART_ICR_IDLECF) && defined(USART_ISR_IDLE) && defined(USART_CR1_IDLEIE)
#define UART_IDLE_ICR 1
#else
#define UART_IDLE_ICR 0
#endif
enum { StageSize = 64 };
typedef struct {
  volatile unsigned char stage[StageSize];
  uint16_t               published, sending;
} UartDma;
static void Publish(FdUartHandle* h, UartDma* dma, uint16_t remaining) {
  const unsigned end   = (StageSize - remaining) % StageSize;
  unsigned       count = (end + StageSize - dma->published) % StageSize;
  const unsigned free  = FdCRing_Free(&h->rx);
  if (count > free) {
    FdAtomicU32_FetchAdd(&h->errors, count - free);
    count = free;
  }
  if (count) {
    void *   first, *second;
    uint16_t a, b;
    FdCRing_WriteReserve(&h->rx, count, &first, &a, &second, &b);
    __DMB();
    for (unsigned i = 0; i < count; ++i) {
      unsigned char* dest = i < a ? (unsigned char*)first + i : (unsigned char*)second + i - a;
      *dest               = dma->stage[(dma->published + i) % StageSize];
    }
    FdCRing_WriteCommit(&h->rx, count);
  }
  dma->published = end;
}
static void Stop(DMA_Stream_TypeDef* stream) {
  stream->CR &= ~DMA_SxCR_EN;
  while (stream->CR & DMA_SxCR_EN) {}
  __DMB();
}
//@% for inst in Uart.instances
//@% set prefix = "FdUart_" ~ inst.name ~ "_"
//@% set uart = inst.peripheral
//@% set rx = ParseDma(inst.dma["rx"], device.dmaArch)
//@% set tx = ParseDma(inst.dma["tx"], device.dmaArch)
FdUartHandle /*@ inst.name @*/;
static UartDma /*@ prefix -@*/       dma;
static unsigned char /*@ prefix -@*/ tx[/*@ inst.txBufSz @*/], /*@ prefix -@*/ rx[/*@ inst.rxBufSz @*/];
//@% for signal, cfg in [('rx',rx),('tx',tx)]
static DMA_Stream_TypeDef* const /*@ prefix ~ signal -@*/ Stream = /*@ cfg.irqName @*/;
static void /*@ prefix ~ signal -@*/                      Clear(void) {
  //@% for flag in ['TC','HT','TE','DME','FE']
  /*@ "LL_DMA_ClearFlag_" ~ flag ~ cfg.irqFlagNum @*/ (/*@ cfg.dma @*/);
  //@% endfor
}
//@% endfor
static void /*@ prefix -@*/ StartTx(void) {
  UartDma* dma  = &/*@ prefix -@*/ dma;
  FdCRing* ring = &/*@ inst.name @*/.tx;
  if (dma->sending || !FdCRing_Size(ring)) return;
  void *   first, *second;
  uint16_t a, b;
  FdCRing_ReadReserve(ring, &first, &a, &second, &b);
  dma->sending               = a;
  DMA_Stream_TypeDef* stream = /*@ prefix -@*/ txStream;
  stream->M0AR               = (uint32_t)(uintptr_t)first;
  stream->NDTR               = a;
  __DMB();
  stream->CR |= DMA_SxCR_EN;
}
static void /*@ prefix -@*/ kick(void) {
  FdDrvAtomicState state = FdDrv_AtomicStart();
  /*@ prefix -@*/ StartTx();
  FdDrv_AtomicEnd(state);
}
void /*@ prefix -@*/ TxIrq(void) {
  if (!/*@ prefix -@*/ dma.sending) return;
  const bool fault = /*@ "LL_DMA_IsActiveFlag_TE" ~ tx.irqFlagNum @*/ (/*@ tx.dma @*/) ||
                     /*@ "LL_DMA_IsActiveFlag_DME" ~ tx.irqFlagNum @*/ (/*@ tx.dma @*/);
  if (!fault && !/*@ "LL_DMA_IsActiveFlag_TC" ~ tx.irqFlagNum @*/ (/*@ tx.dma @*/)) return;
  DMA_Stream_TypeDef* stream = /*@ prefix -@*/ txStream;
  UartDma*            dma    = &/*@ prefix -@*/ dma;
  FdUartHandle*       h      = & /*@ inst.name @*/;
  Stop(stream);
  /*@ prefix -@*/ txClear();
  const uint16_t left = stream->NDTR;
  if (fault || left) FdAtomicU32_FetchAdd(&h->errors, 1);
  FdCRing_ReadCommit(&h->tx, dma->sending - left);
  dma->sending = 0;
  if (!fault && !left) /*@ prefix -@*/
    StartTx();
}
static void /*@ prefix -@*/ Receive(void) {
  FdUartHandle*       h      = & /*@ inst.name @*/;
  UartDma*            dma    = &/*@ prefix -@*/ dma;
  DMA_Stream_TypeDef* stream = /*@ prefix -@*/ rxStream;
  USART_TypeDef*      uart   = /*@ uart @*/;
#if UART_IDLE_ICR
  const uint32_t status = uart->ISR;
  const bool     bad    = status & (USART_ISR_ORE | USART_ISR_PE | USART_ISR_FE | USART_ISR_NE);
  if (status & USART_ISR_IDLE) uart->ICR = USART_ICR_IDLECF;
#else
  const uint32_t status = uart->SR;
  const bool     bad    = status & (USART_SR_ORE | USART_SR_PE | USART_SR_FE | USART_SR_NE);
#endif
  const bool fault = /*@ "LL_DMA_IsActiveFlag_TE" ~ rx.irqFlagNum @*/ (/*@ rx.dma @*/) ||
                     /*@ "LL_DMA_IsActiveFlag_DME" ~ rx.irqFlagNum @*/ (/*@ rx.dma @*/);
  const bool half  = /*@ "LL_DMA_IsActiveFlag_HT" ~ rx.irqFlagNum @*/ (/*@ rx.dma @*/);
  const bool full  = /*@ "LL_DMA_IsActiveFlag_TC" ~ rx.irqFlagNum @*/ (/*@ rx.dma @*/);
  const bool late  = half && full;
  // A boundary reached after the snapshot must remain pending.
  if (half) /*@ "LL_DMA_ClearFlag_HT" ~ rx.irqFlagNum @*/
    (/*@ rx.dma @*/);
  if (full) /*@ "LL_DMA_ClearFlag_TC" ~ rx.irqFlagNum @*/
    (/*@ rx.dma @*/);
  if (bad || fault) {
    Stop(stream);
#if UART_IDLE_ICR
    uart->ICR = USART_ICR_ORECF | USART_ICR_PECF | USART_ICR_FECF | USART_ICR_NECF;
#else
    (void)uart->DR;
#endif
    /*@ prefix -@*/ rxClear();
  }
  if (bad || fault || late) {
    FdAtomicU32_FetchAdd(&h->errors, 1);
    dma->published = (StageSize - stream->NDTR) % StageSize;
  } else {
    Publish(h, dma, stream->NDTR);
  }
  if (bad || fault) {
    dma->published = 0;
    stream->NDTR   = StageSize;
    __DMB();
    stream->CR |= DMA_SxCR_EN;
  }
}
void /*@ prefix -@*/ RxIrq(void) {
  // FDGEN assigns the UART and both DMA vectors the same preemption priority.
  if (!/*@ inst.name @*/.kick) return;
  /*@ prefix -@*/ Receive();
}
void /*@ prefix -@*/ Update(FdUartHandle* h) {
  (void)h;
  FdDrvAtomicState state = FdDrv_AtomicStart();
#if !UART_IDLE_ICR
  /*@ prefix -@*/ Receive();
#endif
  /*@ prefix -@*/ StartTx();
  FdDrv_AtomicEnd(state);
}
bool /*@ prefix -@*/ Init(FdUartHandle* h) {
  __FDGEN__CLK_EN(/*@ uart @*/)
  __FDGEN__CLK_EN(/*@ rx.dma @*/)
  __FDGEN__IRQ_EN(/*@ uart @*/, /*@ inst.irq["uart"] @*/)
  __FDGEN__IRQ_BIND(/*@ uart @*/, /*@ prefix -@*/ RxIrq)
  //@% for signal,cfg in [('rx',rx),('tx',tx)]
  __FDGEN__IRQ_EN(/*@ cfg.irqName @*/, /*@ inst.irq["uart"] @*/)
  __FDGEN__IRQ_BIND(/*@ cfg.irqName @*/, /*@ prefix ~ signal.capitalize() -@*/ Irq)
  //@% endfor
  USART_TypeDef* uart    = /*@ uart @*/;
  const uint32_t baud    = /*@ inst.baud @*/;
  const uint32_t divisor = (PeriphBusClk(uart) + baud / 2) / baud;
  if (divisor < 16 || divisor > UINT16_MAX || h->kick) return false;
  uart->CR1 = uart->CR3 = 0;
  uart->BRR             = divisor;
  uart->CR2             = /*@ "USART_CR2_STOP_1" if inst.stopBits == 2 else "0" @*/;
  FdCRing_Init(&h->tx, /*@ prefix -@*/ tx, sizeof(/*@ prefix -@*/ tx));
  FdCRing_Init(&h->rx, /*@ prefix -@*/ rx, sizeof(/*@ prefix -@*/ rx));
  h->rxReserved = h->txReserved = 0;
  FdAtomicU32_Store(&h->errors, 0);
  h->kick                       = /*@ prefix -@*/ kick;
  /*@ prefix -@*/ dma.published = /*@ prefix -@*/ dma.sending = 0;
  //@% for signal,cfg in [('rx',rx),('tx',tx)]
  {
    DMA_Stream_TypeDef* stream = /*@ prefix ~ signal -@*/ Stream;
    Stop(stream);
    /*@ prefix ~ signal -@*/ Clear();
    stream->FCR = 0;
#if UART_IDLE_ICR
    stream->PAR = (uint32_t)&uart->/*@ "RDR" if signal == "rx" else "TDR" @*/;
#else
    stream->PAR = (uint32_t)&uart->DR;
#endif
    stream->CR = /*@ cfg.channel @*/ | /*@ cfg.prio @*/ | DMA_SxCR_MINC | DMA_SxCR_TCIE | DMA_SxCR_TEIE | DMA_SxCR_DMEIE |
        /*@ "DMA_SxCR_CIRC | DMA_SxCR_HTIE" if signal == "rx" else "DMA_SxCR_DIR_0" @*/;
  }
  //@% endfor
  DMA_Stream_TypeDef* stream = /*@ prefix -@*/ rxStream;
  stream->M0AR               = (uint32_t)/*@ prefix -@*/ dma.stage;
  stream->NDTR               = StageSize;
  __DMB();
  stream->CR |= DMA_SxCR_EN;
#if UART_IDLE_ICR
  uart->ICR = USART_ICR_IDLECF | USART_ICR_ORECF | USART_ICR_PECF | USART_ICR_FECF | USART_ICR_NECF;
#else
  (void)uart->SR;
  (void)uart->DR;
#endif
  uart->CR3 = USART_CR3_DMAR | USART_CR3_DMAT | USART_CR3_EIE;
  uart->CR1 = USART_CR1_UE | USART_CR1_TE | USART_CR1_RE
#if UART_IDLE_ICR
              | USART_CR1_IDLEIE
#endif
              //@% if inst.wordLength == 9
              | USART_CR1_M
              //@% endif
              //@% if inst.parity != "none"
              | USART_CR1_PCE | USART_CR1_PEIE
              //@% endif
              //@% if inst.parity == "odd"
              | USART_CR1_PS
      //@% endif
      ;
  return true;
}
void /*@ prefix -@*/ Deinit(FdUartHandle* h) {
  FdDrvAtomicState state = FdDrv_AtomicStart();
  /*@ uart @*/->CR1 = /*@ uart @*/->CR3 = 0;
  Stop(/*@ prefix -@*/ rxStream);
  Stop(/*@ prefix -@*/ txStream);
  /*@ prefix -@*/ rxClear();
  /*@ prefix -@*/ txClear();
  h->kick = NULL;
  FdDrv_AtomicEnd(state);
}
//@% endfor

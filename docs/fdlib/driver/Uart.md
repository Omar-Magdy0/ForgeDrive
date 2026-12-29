# UART

[Uart.h](@${fdBase}$@/fdlib/driver/Uart.h) exposes an independent byte stream per generated instance. See the [configuration reference](index.md#fddrvcfg-reference) and the [DVP configuration](@${fdBase}$@/Dvp/platform/stm32/FdDrvCfg.py).

## Methods

| Operation via `Fd::Dut` | Contract |
|---|---|
| `Init()`, `Deinit()` | Start after driver initialization. Check the Boolean result. Stop all users before deinitializing. Shutdown discards pending data and invalidates spans. |
| `Update()` | Call regularly from the application. Services backend progress. The backend selects how to publish partial bursts. |
| `WriteAvailable()`, `Write(data, length)` | Return free space and bytes accepted. A write that cannot fit returns zero. |
| `ReadAvailable()`, `Read(data, length)` | Return queued bytes and bytes copied. Reads may be short. |
| `WriteReserve(count, &first, &a, &second, &b)`, `WriteCommit(length)` | Reserve exactly count bytes and publish a prefix across the two spans. |
| `ReadReserve(&first, &a, &second, &b)`, `ReadCommit(length)` | Borrow queued bytes and consume a prefix. The unread suffix stays queued. |
| `Flush()` | Request progress. A nonzero result means bytes remain queued, including active DMA. Zero gives no guarantee of physical transmission or peer delivery. |
| `Errors()` | Count dropped RX bytes and detected UART or DMA fault events since initialization. The counter wraps at 32 bits. |

Each static ring holds one byte less than its configured size. Use one application owner per direction. Finish each reservation before another operation in that direction. A successful commit releases both spans, including for length zero. An oversized commit fails and leaves the reservation open.

## STM32F4

Select a peripheral number, GPIO pair, DMA stream and channel for each direction, and one priority for all three vectors. FDGEN checks the device, routes and exclusive stream and pin claims. Check package pin availability against the board. Word length includes parity. Supported formats are 8N, 7E, 7O, 8E and 8O with one or two stop bits. Init checks the rounded peripheral clock divisor for 16× oversampling.

TX DMA reads a contiguous ring span. Completion releases the transferred prefix and starts the next span. A partial fault leaves the suffix queued for retry on Update. DMA completion can precede the final stop bit.

Circular DMA receives into 64 bytes of staging storage. Half and full interrupts publish continuous traffic. The backend enables IDLE when the peripheral provides a dedicated write-to-clear flag in ICR. STM32F4 requires an SR then DR read to clear IDLE, so Update publishes short bursts there. Both paths use the same publication cursor. FDGEN assigns the UART and DMA vectors equal preemption priority. Update masks interrupts around foreground publication using the driver atomic guard.

Service interrupts within half a buffer of wire time. Simultaneous half and full flags indicate late service and discard the ambiguous interval. A full ring drops new bytes. UART and RX DMA errors discard unpublished bytes and restart reception.

## Host

Set `index` from 0 through 15. The SIL listener uses loopback port 5016 plus index. Framing settings carry no timing or encoding effects. Update and TX kicks poll the listener and perform bounded nonblocking transfers. One client owns the stream until EOF or socket failure. Buffered RX and unsent TX survive reconnect. TCP acceptance retires sent bytes. A full RX ring applies TCP backpressure.

## Verification

Build the Uart DVP procedure for Host or STM32F401XC. Connect PA2 to PA3 on the target or echo bytes on TCP port 5016 on Host. The loopback test alternates short and long bursts across ring boundaries. The DVP control connection uses its separate I/O driver.

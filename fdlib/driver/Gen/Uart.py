from Field import Field


FIELDS = {
  "Uart.instances": Field(list, "UART instances"),
  "Uart.instances.name": Field(str, "API identifier"),
  "Uart.instances.txBufSz": Field(int, "Transmit buffer in bytes", 2, 65535),
  "Uart.instances.rxBufSz": Field(int, "Receive buffer in bytes", 2, 65535),
  "Uart.instances.baud": Field(int, "Bits per second", 1, 6000000, 115200),
  "Uart.instances.wordLength": Field(int, "Word bits including parity", 8, 9, 8),
  "Uart.instances.parity": Field(str, "none, even or odd", default="none"),
  "Uart.instances.stopBits": Field(int, "Stop bits", 1, 2, 1),
}

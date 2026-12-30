from Field import Field


FIELDS = {
  "Usbxch.instances": Field(list, "Exchange instances"),
  "Usbxch.instances.name": Field(str, "API identifier"),
  "Usbxch.instances.txBufSz": Field(int, "Transmit buffer in bytes", 1),
  "Usbxch.instances.rxBufSz": Field(int, "Receive buffer in bytes", 1),
}

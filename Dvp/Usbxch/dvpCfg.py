# Exercise commands and scaling without binding bridge pins, ADC or DMA.
dvpCfg = {
  "usb": {
    "vid": 0xFFFF,
    "pid": 0x0001,
    "langid_string": 0x0409,
    "class": "usbxch",
    "manufacturer_string": "ForgeDrive",
    "product": "ForgeDriveMC",
    "configuration": "Default Configuration",
    "interface": "PMSM Drive",
    "gpio": {"dp": ("A", 11, "AF10_PP", None, "very_high"), "dm": ("A", 12, "AF10_PP", None, "very_high")},
    "irq": {"usb": 6},
  },
  "usbxch": {"instances": [{"name": "USB1", "tx_bufsize": 2048, "rx_bufsize": 512}]},
}

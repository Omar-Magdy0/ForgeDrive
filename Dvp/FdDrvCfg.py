# Exercise commands and scaling without binding bridge pins, ADC or DMA.
IoPort = {
  "Usb": {
    "vid": 0xFFFF,
    "pid": 0x0001,
    "langIdString": 0x0409,
    "class": "usbxch",
    "manufacturerString": "ForgeDrive",
    "product": "ForgeDriveMC",
    "configuration": "Default Configuration",
    "interface": "PMSM Drive",
    "gpio": {"dp": ("A", 11, "AF10_PP", None, "veryHigh"), "dm": ("A", 12, "AF10_PP", None, "veryHigh")},
    "irq": {"usb": 6},
  },
  "Usbxch": {"instances": [{"name": "IoPort", "txBufSz": 64, "rxBufSz": 64}]},
}
drvCfg = {**IoPort}
hooks = {"preSetup": None, "postSetup": None, "postRender": None, "postDirectives": None}

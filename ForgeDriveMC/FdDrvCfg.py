drvCfg = {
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
  "Remap": {},
  "Usbxch": {"instances": [{"name": "USB1", "txBufSz": 2048, "rxBufSz": 512}]},
  "Timer": {"instances": [{"name": "TIMERxMC", "tim": 10, "irq": {"tim": 2}}]},
  "Mc3p": {
    "vsScl": 60,
    "csScl": 50,
    "adcRes": 12,
    "currentSensing": {"topology": "twoInline", "calSplLog2": 10},
    "instances": [
      {
        "name": "MC3P1",
        "pwm": {"tim": 1, "vh": (1, 1), "wh": (1, 2), "uh": (1, 3), "vl": (1, -1), "wl": (1, -2), "ul": (1, -3)},
        "analog": {"adc": 1, "inj": {"vsbus": (0, 15), "vsu": (1, 15), "vsv": (2, 15), "vsw": (3, 15), "csw": (4, 15), "csu": (6, 15)}, "bg": {"temp": (18, 56), "pot": (18, 56)}},
        "dma": {"bg": ("DMA1_STREAM0_CH1", "medium")},
        "irq": {"sync": 0, "tim": 1, "bkin": 0, "bg": 5},
        "gpio": {
          "vh": ("A", 8, "AF1_PP", None, "low"),
          "wh": ("A", 9, "AF1_PP", None, "low"),
          "uh": ("A", 10, "AF1_PP", None, "low"),
          "vl": ("B", 13, "AF1_PP", None, "low"),
          "wl": ("B", 14, "AF1_PP", None, "low"),
          "ul": ("B", 15, "AF1_PP", None, "low"),
          "vsbus": ("A", 0, "AN", None, "low"),
          "vsu": ("A", 1, "AN", None, "low"),
          "vsv": ("A", 2, "AN", None, "low"),
          "vsw": ("A", 3, "AN", None, "low"),
          "csw": ("A", 4, "AN", None, "low"),
          "csu": ("A", 5, "AN", None, "low"),
          "temp": ("A", 6, "AN", None, "low"),
          "pot": ("A", 7, "AN", None, "low"),
        },
      }
    ],
  },
}
hooks = {"preSetup": None, "postSetup": None, "postRender": None, "postDirectives": None}

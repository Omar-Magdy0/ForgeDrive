commonCfg = {"Remap": {}}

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
  "Usbxch": {"instances": [{"name": "Io", "txBufSz": 64, "rxBufSz": 128}]},
}

drvCfg = {
  "Gpio": {"instances": [
    {"name": "Dut", "gpio": {"pin": ("B", 5, "IN", None, "low")}, "trigger": "both", "irq": {"gpio": 2}},
    {"name": "Rise", "gpio": {"pin": ("B", 6, "IN", None, "low")}, "trigger": "rising", "irq": {"gpio": 2}},
    {"name": "Fall", "gpio": {"pin": ("B", 7, "IN", None, "low")}, "trigger": "falling", "irq": {"gpio": 2}},
    {"name": "Drive", "gpio": {"pin": ("B", 8, "OUT_PP", None, "low")}, "initial": True},
  ]},
  "Hall": {"instances": [{
    "name": "Dut", "tim": 3, "irq": {"hall": 2},
    "gpio": {signal: ("B", pin, "AF2_PP", "PU", "low") for signal, pin in zip("abc", (4, 5, 0))},
  }]},
  "Encoder": {"instances": [{
    "name": "Dut", "tim": 2, "index": True, "irq": {"index": 2},
    "gpio": {"a": ("A", 0, "AF1_PP", "PU", "low"), "b": ("A", 1, "AF1_PP", "PU", "low"),
             "z": ("B", 5, "IN", "PU", "low")},
  }]},
  "Uart": {"instances": [dict(name="Dut", txBufSz=127, rxBufSz=129, uart=2, irq={"uart": 5},
    gpio={"tx": ("A", 2, "AF7_PP", None, "high"), "rx": ("A", 3, "AF7_PP", "PU", "high")},
    dma={"tx": ("DMA1_STREAM6_CH4", "medium"), "rx": ("DMA1_STREAM5_CH4", "high")})]},
  "Adc": {"instances": [{"name": "Dut", "adc": 1, "channels": [0, 1, 2]}]},
  "Timer": {"instances": [{
    "name": "Dut",
    "tim": 2, "irq": {"tim": 2},
    "channels": [
      {"channel": 1, "mode": "pwm", "gpio": {"pin": ("A", 0, "AF1_PP", None, "low")}},
      {"channel": 2, "mode": "capture", "event": True, "gpio": {"pin": ("A", 1, "AF1_PP", None, "low")}},
      {"channel": 3, "mode": "compare", "event": True},
    ],
  }]},
  "Mc3p": {
    "vsScl": 60,
    "csScl": 50,
    "adcRes": 12,
    "currentSensing": {"topology": "twoInline", "calSplLog2": 10},
    "instances": [
      {
        "name": "Dut",
        "pwm": {"tim": 1, "vh": (1, 1), "wh": (1, 2), "uh": (1, 3), "vl": (1, -1), "wl": (1, -2), "ul": (1, -3)},
        "analog": {"adc": 1, "inj": {"vsbus": (0, 15), "vsu": (1, 15), "vsv": (2, 15), "vsw": (3, 15), "csw": (4, 15), "csu": (5, 15)}, "bg": {"temp": (6, 56), "pot": (7, 56)}},
        "dma": {"bg": ("DMA2_STREAM0_CH0", "medium")},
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

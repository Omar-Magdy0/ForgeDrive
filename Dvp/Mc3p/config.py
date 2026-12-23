def procedures(device, transport):
  # Template resource bindings only. Keep the six bridge pins in input mode.
  pins = {"uh": ("A", 8), "vh": ("A", 9), "wh": ("A", 10), "ul": ("B", 13), "vl": ("B", 14), "wl": ("B", 15)}
  instance = {
    "name": "Bridge",
    "pwm": {"tim": 1, "uh": (1, 1), "vh": (1, 2), "wh": (1, 3), "ul": (1, -1), "vl": (1, -2), "wl": (1, -3)},
    "analog": {"adc": 1, "inj": {"vsbus": (0, 15), "vsu": (1, 15), "vsv": (4, 15), "vsw": (5, 15), "csu": (6, 15), "csv": (7, 15)}, "bg": {"temp": (18, 56), "ref": (17, 56)}},
    "dma": {"bg": ("DMA2_STREAM0_CH0", "medium")},
    "irq": {"sync": 2, "tim": 3, "bkin": 1, "bg": 5},
    "gpio": {key: (*pin, "IN", None, "low") for key, pin in pins.items()},
  }
  config = {"mc3p": {"vs_scale": 60, "cs_scale": 50, "current_sensing": {"topology": "two_inline"}, "instances": [instance]}}
  yield "mc3p", "MC3P-MOCK" if device == "host" else "MC3P-SCALE", config

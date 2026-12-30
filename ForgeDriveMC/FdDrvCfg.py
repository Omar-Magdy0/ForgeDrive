# Firmware configuration for host simulation and hardware targets.
firmwareConfig = {"host": {"position": "Model"}, "nonHost": {"position": "Hall"}}

# Physical bindings available to the firmware build.
positionInputs = {
  "host": {"Hall": {"instances": [{"name": "Hall1"}]}, "Encoder": {"instances": [{"name": "Encoder1", "index": True}]}},
  "stm32": {
    "Hall": {"instances": [{"name": "Hall1", "tim": 3, "irq": {"hall": 1}, "gpio": {signal: ("B", pin, "AF2_PP", "PU", "low") for signal, pin in zip("abc", (4, 5, 0))}}]},
    "Encoder": {
      "instances": [
        {"name": "Encoder1", "tim": 4, "index": True, "irq": {"index": 1}, "gpio": {"a": ("B", 6, "AF2_PP", "PU", "low"), "b": ("B", 7, "AF2_PP", "PU", "low"), "z": ("B", 9, "IN", "PU", "low")}}
      ]
    },
  },
}


def drvCfg(ctx):
  platform = ctx["device"]["platform"]
  target = "host" if platform == "host" else "nonHost"
  position = firmwareConfig[target]["position"]
  if position == "Model" and target != "host":
    raise ValueError("Model position feedback requires Host SIL")
  if position not in ("Model", "OpenLoop", "Hall", "Encoder"):
    raise ValueError(f"Invalid {target} position source {position!r}. Choose from Hall, Encoder, OpenLoop or Model.")
  posDriver = {position: positionInputs[platform][position]} if position in ("Hall", "Encoder") else {}
  ctx["configExports"]["position"] = position
  return {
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
    **posDriver,
  }

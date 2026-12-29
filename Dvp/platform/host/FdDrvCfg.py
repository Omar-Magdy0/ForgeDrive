commonCfg = {}

IoPort = {"Usbxch": {"instances": [{"name": "Io", "txBufSz": 64, "rxBufSz": 128}]}}

drvCfg = {
  "Gpio": {"instances": [
    {"name": "Dut", "mode": "IN", "trigger": "both"},
    {"name": "Rise", "mode": "IN", "trigger": "rising"},
    {"name": "Fall", "mode": "IN", "trigger": "falling"},
    {"name": "Drive", "mode": "OUT_PP", "initial": True},
  ]},
  "Hall": {"instances": [{"name": "Dut"}]},
  "Encoder": {"instances": [{"name": "Dut", "index": True}]},
  "Uart": {"instances": [dict(name="Dut", txBufSz=127, rxBufSz=129, index=0)]},
  "Adc": {"instances": [{"name": "Dut", "adc": 1, "channels": [0, 1, 2]}]},
  "Timer": {"instances": [{
    "name": "Dut",
    "channels": [
      {"channel": 1, "mode": "pwm"},
      {"channel": 2, "mode": "capture", "event": True},
      {"channel": 3, "mode": "compare", "event": True},
    ],
  }]},
  "Mc3p": {
    "vsScl": 60,
    "csScl": 50,
    "adcRes": 12,
    "currentSensing": {"topology": "twoInline"},
    # FDGEN derives the sector tables from the logical scan channels.
    "instances": [{
      "name": "Dut",
      "pwm": {},
      "gpio": {},
      "analog": {"inj": {"vsbus": (0, 15), "vsu": (1, 15), "vsv": (2, 15), "vsw": (3, 15), "csw": (4, 15), "csu": (5, 15)}},
    }],
  },
}

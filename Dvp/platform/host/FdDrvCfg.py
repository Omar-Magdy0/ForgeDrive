commonCfg = {}

IoPort = {"Usbxch": {"instances": [{"name": "Io", "txBufSz": 64, "rxBufSz": 128}]}}

drvCfg = {
  "Timer": {"instances": [{"name": "Dut"}]},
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

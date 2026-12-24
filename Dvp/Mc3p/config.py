def procedures(device, transport):
  # Exercise commands and scaling without binding bridge pins, ADC or DMA.
  bridge = {"external_bridge": True, "vs_scale": 60, "cs_scale": 50, "instances": [{"name": "Bridge"}]}
  yield "mc3p", "MC3P-MOCK", {"mc3p": bridge}

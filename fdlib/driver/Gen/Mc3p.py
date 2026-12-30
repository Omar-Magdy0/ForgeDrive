from Field import Field


FIELDS = {
  "Mc3p.instances": Field(list, "Bridge instances"),
  "Mc3p.instances.name": Field(str, "API identifier"),
  "Mc3p.vsScl": Field(int, "Voltage scale in V", 1),
  "Mc3p.csScl": Field(int, "Current scale in A", 1),
  "Mc3p.adcRes": Field(int, "ADC resolution in bits", 1, 31),
}

IMPLEMENTATION_FIELDS = {
  "Mc3p.currentSensing": Field(dict, "Sensing settings"),
  "Mc3p.currentSensing.topology": Field(str, "Current sensor layout"),
  "Mc3p.instances.pwm": Field(dict, "Phase output map"),
  "Mc3p.instances.gpio": Field(dict, "Signal pin map"),
  "Mc3p.instances.analog": Field(dict, "ADC settings"),
  "Mc3p.instances.analog.inj": Field(dict, "Injected signal map"),
}


def Prepare(ctx, backend):
  mc3pCfg = ctx["drvCfg"]["Mc3p"]
  mc3pCfg["trapSectors"] = [
    ["Comp", "LOn", "Float"],  # TRAP1
    ["Comp", "Float", "LOn"],  # TRAP2
    ["Float", "Comp", "LOn"],  # TRAP3
    ["LOn", "Comp", "Float"],  # TRAP4
    ["LOn", "Float", "Comp"],  # TRAP5
    ["Float", "LOn", "Comp"],  # TRAP6
  ]

  # The public inline methods need the sector table even with a consumer implementation.
  if "Mc3p" in ctx["exclude"]:
    return
  topology = mc3pCfg["currentSensing"]["topology"]
  if topology not in ("twoInline", "twoShunt", "threeShunt", "singleShunt", "inline"):
    raise ValueError(f"Unknown Mc3p.currentSensing.topology {topology!r}. Use camelCase, for example 'twoInline'.")

  phNames = ["u", "v", "w"]

  for inst in mc3pCfg["instances"]:
    if hasattr(backend, "Mc3p"):
      backend.Mc3p.ValidateMc3p(inst, mc3pCfg, ctx["device"])
    for name in inst["pwm"]:
      if name != "tim" and inst["gpio"].get(name) is None:
        ctx["error"].append(f"[MC3P] gpio for pwm signal {name} not found")

    if topology in ["twoShunt", "twoInline", "threeShunt"]:
      inst["csFound"] = {phase[2] for phase in inst["analog"]["inj"] if phase.startswith("cs") and len(phase) == 3}
      inst["csMissing"] = set(phNames) - inst["csFound"]
      if len(inst["csMissing"]) != (0 if topology == "threeShunt" else 1):
        ctx["error"].append(f"[MC3P] Invalid current-sensing configuration: unexpected missing phases, found {len(inst['csMissing'])}. Configured phases: {sorted(inst['csFound'])}.")

  for inst in mc3pCfg["instances"]:
    # generate voltage sense vector for trapezoidal adc config
    inst["trapVsVector"] = [{"phase": phNames[phases.index("Float")].upper(), "ch": inst["analog"]["inj"]["vs" + phNames[phases.index("Float")]][0], "sign": 1} for phases in mc3pCfg["trapSectors"]]
    # generate current sense vector for trapezoidal commutation current sense
    if topology == "threeShunt":
      inst["trapCsVector"] = [{"phase": phNames[phases.index("LOn")].upper(), "ch": inst["analog"]["inj"]["cs" + phNames[phases.index("LOn")]][0], "sign": -1} for phases in mc3pCfg["trapSectors"]]

    elif topology in ["twoShunt", "twoInline"]:
      inst["trapCsVector"] = []
      for phases in mc3pCfg["trapSectors"]:
        selected = None

        for st, sign in [("LOn", -1), ("Comp", 1)]:
          phase = phNames[phases.index(st)]

          if phase in inst["csFound"]:
            selected = {"phase": phase.upper(), "ch": inst["analog"]["inj"]["cs" + phase][0], "sign": sign}
            break
        if selected is None:
          ctx["error"].append(f"[MC3P] Trap current sensing: no measurable phase found for sector {len(inst['trapCsVector']) + 1}. Neither the L_ON nor COMP phase has a current sensor.")
        inst["trapCsVector"].append(selected)
    elif topology == "inline":
      pass

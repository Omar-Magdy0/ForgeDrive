def PrepareMc3p(ctx):
  mc3pCfg = ctx["drvCfg"]["Mc3p"]
  mc3pCfg["trapSectors"] = [
    ["Comp", "LOn", "Float"],  # TRAP1
    ["Comp", "Float", "LOn"],  # TRAP2
    ["Float", "Comp", "LOn"],  # TRAP3
    ["LOn", "Comp", "Float"],  # TRAP4
    ["LOn", "Float", "Comp"],  # TRAP5
    ["Float", "LOn", "Comp"],  # TRAP6
  ]

  mc3pCfg["trapTable"] = ",\n".join(f"  [FdMc3pSector_Trap{i + 1} - 1] = {{ {{ {', '.join(f'FdMc3pPhaseState_{p}' for p in phases)} }} }}" for i, phases in enumerate(mc3pCfg["trapSectors"]))

  # The public inline methods need the sector table even with a consumer implementation.
  if "Mc3p" in ctx["exclude"]:
    return
  if "Adc" not in ctx["drvs"]:
    ctx["drvs"].append("Adc")
  topology = mc3pCfg["currentSensing"]["topology"]
  if topology not in ("twoInline", "twoShunt", "threeShunt", "singleShunt", "inline"):
    raise ValueError(f"Unknown Mc3p.currentSensing.topology {topology!r}. Use camelCase, for example 'twoInline'.")

  phNames = ["u", "v", "w"]

  ## validation , adding errors/warnings
  for inst in mc3pCfg["instances"]:
    if ctx["device"]["platform"] == "stm32":
      ValidateStm32Acquisition(inst, mc3pCfg)
    # gpio linkage
    pwmGpio = []
    for name, val in inst["pwm"].items():
      if name == "tim":
        continue
      gpio = inst["gpio"].get(name)
      if gpio is not None:
        pwmGpio.append(inst["gpio"][name])
      else:
        ctx["error"].append(f"[MC3P] gpio for pwm signal {name} not found")
    inst["pwmGpio"] = pwmGpio

    analogGpio = []
    for name, val in inst["analog"].items():
      if name == "adc":
        continue
      gpio = inst["gpio"].get(name)
      if gpio is not None:
        analogGpio.append(inst["gpio"][name])
    inst["analogGpio"] = analogGpio

    if topology in ["twoShunt", "twoInline", "threeShunt"]:
      inst["csFound"] = {phase[2] for phase in inst["analog"]["inj"] if phase.startswith("cs") and len(phase) == 3}
      inst["csMissing"] = set(phNames) - inst["csFound"]
      if len(inst["csMissing"]) == (0 if topology == "threeShunt" else 1):
        inst["csMissing"] = sorted(inst["csMissing"])
        inst["csFound"] = sorted(inst["csFound"])
      else:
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


def ValidateStm32Acquisition(inst, cfg):
  label = f"MC3P {inst['name']}"
  sensing = cfg["currentSensing"]
  topology = sensing["topology"]
  if topology not in ("twoInline", "twoShunt", "threeShunt"):
    raise ValueError(f"{label}: unsupported STM32 topology {topology!r}. Use twoInline, twoShunt or threeShunt.")
  if inst["pwm"]["tim"] != 1:
    raise ValueError(f"{label}: injected acquisition requires TIM1 TRGO.")
  if inst["analog"]["adc"] != 1:
    raise ValueError(f"{label}: reference calibration requires ADC1.")
  if cfg["adcRes"] != 12:
    raise ValueError(f"{label}: acquisition requires 12-bit ADC resolution.")
  exponent = sensing.get("calSplLog2", 10)
  if not isinstance(exponent, int) or not 0 <= exponent <= 20:
    raise ValueError(f"{label}: calSplLog2 must be between 0 and 20 for a 32-bit sum.")
  inj = inst["analog"]["inj"]
  required = {"vsbus", "vsu", "vsv", "vsw"}
  currents = set(inj) - required
  if not required <= set(inj) or not currents <= {"csu", "csv", "csw"} or len(currents) != (3 if topology == "threeShunt" else 2):
    raise ValueError(f"{label}: expected vsbus, vsu, vsv, vsw and the phase currents required by {topology}.")
  bg = inst["analog"].get("bg", {})
  if not 1 <= len(bg) <= 8:
    raise ValueError(f"{label}: analog.bg must contain 1 to 8 background channels for bgData.")
  if inst.get("dma", {}).get("bg", [None])[0] not in ("DMA2_STREAM0_CH0", "DMA2_STREAM4_CH0"):
    raise ValueError(f"{label}: ADC1 background DMA requires DMA2_STREAM0_CH0 or DMA2_STREAM4_CH0.")

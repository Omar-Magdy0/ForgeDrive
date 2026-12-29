def ValidateAdcCommon(cfg, ctx):
  device = ctx["device"]
  if device["family"] != "f4":
    raise ValueError("AdcCommon requires STM32F4")
  if "simulatedMv" in cfg or "inputMv" in cfg:
    raise ValueError("AdcCommon simulation fields require Host")
  if cfg["source"] == "vrefPlus":
    # Only accept packages with a separately bonded reference pin.
    packages = {"401": "V", "411": "V", "446": "VZ",
                "405": "VZI", "407": "VZI", "415": "VZI", "417": "VZI"}
    if device["pinCode"].upper() not in packages.get(device["product"], ""):
      raise ValueError("AdcCommon vrefPlus requires a supported dedicated VREF+ pin")
  if cfg["source"] == "channel":
    if "System" in ctx["exclude"]:
      raise ValueError("AdcCommon channel requires System GPIO initialization")
    pin = {"adc": cfg["adc"], "channels": [cfg["channel"]]}
    ValidateAdc(pin, ctx)
    reference = pin["gpio"][str(cfg["channel"])]
    if device["pinCode"].upper() == "X" and reference[0] == "C":
      raise ValueError("AdcCommon PC reference requires a specific package code")
    cfg["gpio"] = {"reference": reference}


def ValidateAdc(inst, ctx):
  number = inst["adc"]
  if ctx["device"]["family"] != "f4":
    raise ValueError(f"Unsupported ADC{number}")
  device = ctx["device"]
  package = device["pinCode"].upper()
  pins = [("A", ch) for ch in range(8)] + [("B", 0), ("B", 1)] + [("C", ch) for ch in range(6)]
  if number == 3:
    pins[4:10] = [("F", ch) for ch in (6, 7, 8, 9, 10, 3)]
    pins[14:16] = [("F", 4), ("F", 5)]
  for channel in inst["channels"]:
    port, pin = pins[channel]
    if port == "C" and package == "C" and device["product"] in ("401", "411"):
      raise ValueError(f"ADC{number} channel {channel}: PC{pin} unavailable on {device['name']}")
    if port == "F" and (package not in ("Z", "I") or device["product"] not in ("405", "407", "415", "417", "446")):
      raise ValueError(f"ADC{number} channel {channel}: PF{pin} unavailable on {device['name']}")
  inst["gpio"] = {str(ch): (*pins[ch], "AN", None, "low") for ch in inst["channels"]}


def Setup(ctx):
  device = ctx["device"]
  common = ctx["drvCfg"].get("AdcCommon", {})
  if "AdcCommon" not in ctx["exclude"] and common.get("source") == "channel":
    if f"ADC{common['adc']}_BASE" not in ctx["devDef"]["macros"]:
      raise ValueError(f"Unsupported ADC{common['adc']} for AdcCommon")
  for number in device["adc"]:
    if f"ADC{number}_BASE" not in ctx["devDef"]["macros"]:
      raise ValueError(f"Unsupported ADC{number}")

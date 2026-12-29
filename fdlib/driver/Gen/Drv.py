from Config import Validate
import Mc3p
import re

PERIPHERALS = {"Mc3p": Mc3p}


def CollectResources(ctx, backend):
  claims = {"gpio": {}, "dma": {}}

  def Collect(node, path):
    if isinstance(node, list):
      for i, item in enumerate(node):
        Collect(item, (*path[:-1], f"{path[-1]}[{i}]"))
    elif isinstance(node, dict):
      for key, value in node.items():
        if key not in claims or not isinstance(value, dict):
          Collect(value, (*path, key))
          continue
        for signal, cfg in value.items():
          owner = f"{'.'.join(path)}.{signal}"
          size = 5 if key == "gpio" else 2
          if not isinstance(cfg, (tuple, list)) or len(cfg) != size:
            raise ValueError(f"{owner}: {key} requires {size} values")
          name = f"{cfg[0]}{cfg[1]}" if key == "gpio" else str(cfg[0])
          if key == "dma":
            name = re.sub(r"_CH[0-9]+$", "", name) if "_STREAM" in name else name
          resources = claims[key]
          if name in resources:
            kind = key.upper()
            ctx["error"].append(f"[{kind}] : multiple drivers sharing {kind} {name}: {owner} conflicts with {resources[name]['owner']}")
          else:
            resources[name] = {"cfg": cfg if key == "gpio" else cfg[1], "owner": owner}

  converters = {}
  for driver in ("Mc3p", "Adc"):
    if driver in ctx["exclude"]:
      continue
    for inst in ctx["drvCfg"].get(driver, {}).get("instances", []):
      number = inst["analog"].get("adc", 1) if driver == "Mc3p" else inst["adc"]
      if type(number) is not int or number not in range(1, 4):
        raise ValueError(f"Invalid {driver} ADC number {number!r}")
      owner = f"{driver}.{inst['name']}"
      if number in converters:
        raise ValueError(f"ADC{number}: {owner} conflicts with {converters[number]}")
      converters[number] = owner
      if driver == "Adc":
        channels = inst["channels"]
        if not channels or any(type(ch) is not int or ch not in range(16) for ch in channels) or len(set(channels)) != len(channels):
          raise ValueError(f"{owner}: expected distinct external ADC channels 0–15")
        if hasattr(backend.Adc, "ValidateAdc"):
          backend.Adc.ValidateAdc(inst, ctx)
  for name, cfg in ctx["drvCfg"].items():
    if name not in ctx["exclude"]:
      Collect(cfg, (name,))
  ctx["device"].update(claims)
  ctx["device"]["adc"] = converters


def ResolveDrvs(ctx, backend):
  if any(name in ctx["drvCfg"] and name not in ctx["exclude"] for name in ("Adc", "Mc3p")):
    if "AdcCommon" in ctx["exclude"]:
      raise ValueError("Active ADC drivers require AdcCommon")
    ctx["drvCfg"].setdefault("AdcCommon", {})
  for name in ctx["drvCfg"]:
    if name not in ctx["drvs"]:
      ctx["drvs"].append(name)
  ctx["gen"]["DrvAtomic.h"] = None
  Validate(ctx, backend, PERIPHERALS)
  CollectResources(ctx, backend)
  if ctx["error"]:
    raise ValueError("; ".join(ctx["error"]))
  for name, peripheral in PERIPHERALS.items():
    if name in ctx["drvCfg"]:
      peripheral.Prepare(ctx, backend)
  unknown = ctx["exclude"].difference(ctx["drvs"])
  if unknown:
    raise ValueError(f"Unknown driver in buildCfg.exclude: {', '.join(sorted(unknown))}")
  for drv in ctx["drvs"]:
    for ext in (".c", ".h", ".cpp"):
      if ext == ".h" or drv not in ctx["exclude"]:
        ctx["gen"][drv + ext] = None

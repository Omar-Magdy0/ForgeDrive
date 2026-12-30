import importlib
import importlib.util
import re
import sys
from copy import deepcopy
from dataclasses import dataclass
from pathlib import Path

import Adc
import AdcCommon
import Encoder
import Gpio
import Hall
import Mc3p
import Timer
import Uart
import Usbxch
from Field import Field


# Both the generator and standalone schema reference import platform modules.
sys.path.append(str(Path(__file__).resolve().parents[1]))


@dataclass
class Config:
  drivers: dict[str, dict]
  exclude: set[str]
  hooks: dict


def LoadModule(path: Path, name: str):
  spec = importlib.util.spec_from_file_location(name, path)
  if spec is None or spec.loader is None:
    raise ImportError(f"Cannot load {path}")
  module = importlib.util.module_from_spec(spec)
  spec.loader.exec_module(module)
  return module


def LoadCfg(source: str, ctx: dict) -> Config:
  path = Path(source)
  mod = LoadModule(path, "FdDrvCfg") if path.is_file() else importlib.import_module(source)
  drvCfg = getattr(mod, "drvCfg", None)
  if callable(drvCfg):
    drvCfg = drvCfg(ctx)
  if not isinstance(drvCfg, dict):
    raise TypeError("Configuration must define a 'drvCfg' dictionary.")
  for name, cfg in drvCfg.items():
    if not isinstance(name, str) or not re.fullmatch(r"[A-Z][A-Za-z0-9]*", name):
      raise ValueError(f"Expected a PascalCase driver module name, got {name!r}")
    if not isinstance(cfg, dict):
      raise TypeError(f"{name} must be a dictionary.")

  buildCfg = getattr(mod, "buildCfg", {})
  if not isinstance(buildCfg, dict):
    raise TypeError("buildCfg must be a dictionary.")
  exclude = buildCfg.get("exclude", [])
  if not isinstance(exclude, list) or not all(isinstance(name, str) for name in exclude):
    raise TypeError("buildCfg.exclude must be a list of driver names.")
  hooks = getattr(mod, "hooks", {})
  if not isinstance(hooks, dict):
    raise TypeError("hooks must be a dictionary.")
  for stage, hook in hooks.items():
    if stage not in ("preSetup", "postSetup", "postRender", "postDirectives") or (hook is not None and not callable(hook)):
      raise ValueError(f"Invalid hook {stage!r}")
  return Config(deepcopy(drvCfg), set(exclude), hooks)


# Public declarations apply even when a driver implementation is excluded.
PUBLIC_DRIVERS = (AdcCommon, Adc, Gpio, Hall, Encoder, Timer, Uart, Usbxch, Mc3p)
FIELDS = {path: field for driver in PUBLIC_DRIVERS for path, field in driver.FIELDS.items()}


def ValidateFields(ctx, fields: dict[str, Field], *, implementation=False):
  for path, field in fields.items():
    driver, *parents, key = path.split(".")
    if driver not in ctx["drvCfg"] or (implementation and driver in ctx["exclude"]):
      continue
    nodes = [(driver, ctx["drvCfg"][driver])]
    for parent in parents:
      children = []
      for label, node in nodes:
        if not isinstance(node, dict) or parent not in node:
          raise ValueError(f"Missing {label}.{parent}")
        value = node[parent]
        if isinstance(value, list):
          children.extend((f"{label}.{parent}[{i}]", item) for i, item in enumerate(value))
        else:
          children.append((f"{label}.{parent}", value))
      nodes = children
    for label, node in nodes:
      if not isinstance(node, dict):
        raise TypeError(f"{label} must be a dictionary")
      if key not in node and field.default is not None:
        node[key] = deepcopy(field.default)
      value = node.get(key)
      if type(value) is not field.kind:
        raise TypeError(f"{label}.{key} requires {field.kind.__name__}")
      if (field.minimum is not None and value < field.minimum) or (field.maximum is not None and value > field.maximum):
        raise ValueError(f"{label}.{key} outside allowed range")
      if key == "name" and not re.fullmatch(r"[A-Za-z_][A-Za-z0-9_]*", value):
        raise ValueError(f"{label}.name must be a C identifier")


def Validate(ctx, backend, peripherals):
  ValidateFields(ctx, FIELDS)
  for peripheral in peripherals.values():
    ValidateFields(ctx, peripheral.IMPLEMENTATION_FIELDS, implementation=True)
  ValidateFields(ctx, getattr(backend, "FIELDS", {}), implementation=True)
  if "AdcCommon" in ctx["drvCfg"] and "AdcCommon" not in ctx["exclude"]:
    cfg = ctx["drvCfg"]["AdcCommon"]
    source = cfg["source"]
    if source == "auto":
      source = "fixed" if cfg["referenceMv"] else "vrefint"
    if source not in ("vrefint", "fixed", "vrefPlus", "channel"):
      raise ValueError("Invalid AdcCommon source")
    if bool(cfg["referenceMv"]) != (source != "vrefint"):
      raise ValueError(f"AdcCommon {source}: invalid referenceMv")
    if source == "vrefPlus" and cfg["referenceMv"] < 1700:
      raise ValueError("AdcCommon vrefPlus requires at least 1700 mV")
    if source == "channel":
      if cfg["referenceMv"] >= 3600:
        raise ValueError("AdcCommon channel reference must be below full scale")
      if not cfg["adc"] or cfg["channel"] < 0:
        raise ValueError("AdcCommon channel requires adc and channel")
    elif cfg["adc"] or cfg["channel"] >= 0:
      raise ValueError("AdcCommon adc and channel require channel mode")
    cfg["source"] = source
    backend.Adc.ValidateAdcCommon(cfg, ctx)
  if "Timer" not in ctx["exclude"]:
    timers = set()
    for inst in ctx["drvCfg"].get("Timer", {}).get("instances", []):
      seen = set()
      for ch in inst["channels"]:
        number = ch["channel"]
        mode = ch["mode"]
        if number in seen or mode not in ("pwm", "compare", "capture"):
          raise ValueError(f"Invalid or duplicate Timer channel {number}: {mode}")
        seen.add(number)
        if ch["divider"] not in (1, 2, 4, 8) or (mode != "capture" and (ch["filter"] or ch["divider"] != 1)):
          raise ValueError("Invalid Timer capture settings")
        if mode == "compare" and ch["inverted"]:
          raise ValueError("Internal compare has no polarity")
        if set(ch) - {"channel", "mode", "inverted", "divider", "filter", "event", "gpio"}:
          raise ValueError("Unknown Timer channel field")
      if ctx["device"]["platform"] == "stm32":
        if inst["tim"] in timers:
          raise ValueError("Duplicate Timer peripheral")
        timers.add(inst["tim"])
      elif any(ch["filter"] or ch.get("gpio") for ch in inst["channels"]):
        raise ValueError("Host Timer does not support filters or GPIO")
    if "Mc3p" not in ctx["exclude"]:
      for bridge in ctx["drvCfg"].get("Mc3p", {}).get("instances", []):
        if bridge["pwm"].get("tim") in timers:
          raise ValueError("Timer conflicts with Mc3p PWM")
  if "Uart" not in ctx["exclude"]:
    used = set()
    for inst in ctx["drvCfg"].get("Uart", {}).get("instances", []):
      if inst["parity"] not in ("none", "even", "odd") or (inst["wordLength"] == 9 and inst["parity"] == "none"):
        raise ValueError("Uart requires 7 or 8 payload bits")
      resource = backend.Uart.ValidateUart(inst)
      if resource in used:
        raise ValueError(f"Duplicate Uart resource {resource}")
      used.add(resource)
  if "Usbxch" not in ctx["exclude"]:
    for inst in ctx["drvCfg"].get("Usbxch", {}).get("instances", []):
      backend.Usbxch.ValidateUsbxch(inst)
  for driver in ("Gpio", "Hall", "Encoder"):
    if driver not in ctx["drvCfg"]:
      continue
    cfg = ctx["drvCfg"][driver]
    if set(cfg) != {"instances"} or not cfg["instances"]:
      raise ValueError(f"{driver} requires a nonempty instances list")
    if driver in ctx["exclude"]:
      continue
    for inst in cfg["instances"]:
      allowed = {path.split(".")[-1] for path in FIELDS if path.startswith(driver + ".instances.")}
      allowed.update(path.split(".")[-1] for path in backend.FIELDS if path.startswith(driver + ".instances."))
      if set(inst) - allowed:
        raise ValueError(f"Unsupported {driver} settings: {sorted(set(inst) - allowed)}")
      if driver == "Gpio":
        if hasattr(backend.Gpio, "ValidateGpio"):
          backend.Gpio.ValidateGpio(inst)
        if inst["mode"] not in ("IN", "OUT_PP", "OUT_OD"):
          raise ValueError("Unsupported Gpio mode")
        if inst["trigger"] not in ("none", "rising", "falling", "both") or (
            inst["mode"] != "IN" and inst["trigger"] != "none"):
          raise ValueError("Invalid Gpio trigger")
  names = set()
  for driver in ctx["drvCfg"]:
    if f"{driver}.instances.name" not in FIELDS:
      continue
    for inst in ctx["drvCfg"].get(driver, {}).get("instances", []):
      name = inst["name"]
      if name in names:
        raise ValueError(f"Duplicate instance name: {name}")
      names.add(name)


def Reference():
  from Drv import PERIPHERALS

  stm32 = LoadModule(Path(__file__).resolve().parents[1] / "stm32/Gen/Gen.py", "stm32_gen")
  sections = {"Public interfaces": FIELDS}
  for name, peripheral in PERIPHERALS.items():
    sections[f"{name} implementation"] = peripheral.IMPLEMENTATION_FIELDS
  sections["Host implementations"] = LoadModule(Path(__file__).resolve().parents[1] / "host/Gen/Gen.py", "host_gen").FIELDS
  sections["STM32 implementations"] = stm32.FIELDS
  for title, fields in sections.items():
    print(f"### {title}\n")
    print("| Field | Type | Range | Default | Purpose |")
    print("| --- | --- | --- | --- | --- |")
    for path, field in fields.items():
      bounds = f"{field.minimum}–{field.maximum if field.maximum is not None else '∞'}" if field.minimum is not None else "—"
      default = str(field.default) if field.default is not None else "Required"
      print(f"| `{path}` | {field.kind.__name__} | {bounds} | {default} | {field.meaning} |")
    print()


if __name__ == "__main__":
  Reference()

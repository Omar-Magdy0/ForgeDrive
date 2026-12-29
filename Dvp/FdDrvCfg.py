"""Combine common FDGEN modules with one DUT and one I/O configuration."""

import os
from pathlib import Path
from runpy import run_path


def Bind(instances, name):
  if len(instances) != 1:
    raise ValueError(f"Expected one {name} instance")
  instances[0]["name"] = name


procedure = os.environ["DVP_PROCEDURE"]
platform = os.environ["DVP_PLATFORM"]
defaults = run_path(str(Path(__file__).parent / "platform" / platform / "FdDrvCfg.py"))
config = os.environ.get("DVP_CONFIG")
override = run_path(config) if config else {}
if config and not override.keys() & {"commonCfg", "drvCfg", "IoPort"}:
  raise ValueError("DVP configuration must provide commonCfg, drvCfg or IoPort")

# Common modules override by name. DUT and I/O configurations replace whole sections.
commonCfg = {"Systick": {}, **defaults.get("commonCfg", {}), **override.get("commonCfg", {})}
drvCfg = override["drvCfg"] if "drvCfg" in override else {procedure: defaults["drvCfg"][procedure]}
IoPort = override.get("IoPort", defaults["IoPort"])
if procedure not in drvCfg:
  raise ValueError(f"Missing {procedure} in drvCfg")
conflicts = (drvCfg.keys() & IoPort.keys()) | (commonCfg.keys() & (drvCfg.keys() | IoPort.keys()))
if conflicts:
  raise ValueError(f"Modules shared between commonCfg, drvCfg or IoPort: {sorted(conflicts)}")

if procedure == "Gpio":
  if {pin["name"] for pin in drvCfg[procedure]["instances"]} != {"Dut", "Rise", "Fall", "Drive"}:
    raise ValueError("Gpio requires Dut, Rise, Fall and Drive")
else:
  Bind(drvCfg[procedure]["instances"], "Dut")
Bind([i for driver in IoPort.values() for i in driver.get("instances", [])], "Io")
drvCfg = {**drvCfg, **IoPort, **commonCfg}

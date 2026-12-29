from Config import Field

FIELDS = {
  "Gpio.instances.mode": Field(str, "IN, OUT_PP or OUT_OD"),
  "Uart.instances.index": Field(int, "Virtual UART index", 0, 15),
  "AdcCommon.simulatedMv": Field(int, "Simulated full scale in mV", 0, 3600, 3300),
  "AdcCommon.inputMv": Field(int, "Simulated channel voltage in mV or minus one for known voltage", -1, 3600, -1),
}


def ValidateAdcCommon(cfg, ctx):
  if cfg["source"] == "vrefint" and cfg["simulatedMv"] < 1700:
    raise ValueError("AdcCommon simulatedMv must be at least 1700 mV")
  if cfg["source"] != "channel" and cfg["inputMv"] != -1:
    raise ValueError("AdcCommon inputMv requires channel mode")
  if cfg["source"] == "channel":
    if cfg["inputMv"] == -1:
      cfg["inputMv"] = cfg["referenceMv"]
    for inst in ctx["drvCfg"].get("Adc", {}).get("instances", []):
      if "Adc" not in ctx["exclude"] and inst["adc"] == cfg["adc"] and cfg["channel"] in inst["channels"]:
        raise ValueError("AdcCommon reference channel conflicts with Adc")
  if cfg["source"] in ("fixed", "vrefPlus") and cfg["simulatedMv"] != 3300:
    raise ValueError("AdcCommon simulatedMv requires a measured source")


def ValidateUart(inst):
  inst["port"] = 5016 + inst["index"]
  return inst["port"]


def ValidateUsbxch(inst):
  if not 2 <= inst["rxBufSz"] <= 65535:
    raise ValueError(f"Usbxch {inst['name']}: rxBufSz must be between 2 and 65535 bytes.")


def Setup(ctx):
  ctx["gen"]["SilTick.h"] = None
  if "Uart" in ctx["drvCfg"] and "Uart" not in ctx["exclude"]:
    ctx["gen"]["SilServer.h"] = None
  if "Usbxch" in ctx["drvCfg"] and "Usbxch" not in ctx["exclude"]:
    ctx["gen"].update({"SilServer.h": None, "TCPClient.h": None})

from Config import Field

FIELDS = {
  "Uart.instances.index": Field(int, "Virtual UART index", 0, 15),
}


def ValidateUart(inst):
  inst["port"] = 5016 + inst["index"]
  return inst["port"]


def Setup(ctx):
  if "Uart" in ctx["drvCfg"] and "Uart" not in ctx["exclude"]:
    ctx["gen"]["SilServer.h"] = None

def ValidateUsbxch(inst):
  if not 2 <= inst["rxBufSz"] <= 65535:
    raise ValueError(f"Usbxch {inst['name']}: rxBufSz must be between 2 and 65535 bytes.")


def Setup(ctx):
  ctx["gen"]["SilTick.h"] = None
  if "Usbxch" in ctx["drvCfg"] and "Usbxch" not in ctx["exclude"]:
    ctx["gen"].update({"SilServer.h": None, "TCPClient.h": None})

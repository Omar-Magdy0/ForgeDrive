def Setup(ctx):
  ctx["gen"]["SilTick.h"] = None
  if "Usbxch" in ctx["drvCfg"] and "Usbxch" not in ctx["exclude"]:
    ctx["gen"].update({"SilServer.h": None, "TCPClient.h": None})

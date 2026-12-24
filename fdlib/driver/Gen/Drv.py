from Mc3p import PrepareMc3p


def CollectGpio(ctx):
  device = ctx["device"]
  gpios = {}

  def Collect(node, path=()):
    if not isinstance(node, dict):
      return

    for key, val in node.items():
      if not path and key in ctx["exclude"]:
        continue
      if key == "gpio" and isinstance(val, dict):
        owner = ".".join(path)
        for sig, cfg in val.items():
          name = str(cfg[0]) + str(cfg[1])
          ownerSig = f"{owner}.{sig}"
          if name not in gpios:
            gpios[name] = {}
          else:
            ctx["error"].append(f"[GPIO] : multiple drivers sharing GPIO {name}: {ownerSig} conflicts with {gpios[name]['owner']}")
            continue
          gpios[name]["cfg"] = cfg
          gpios[name]["owner"] = ownerSig
      elif isinstance(val, dict):
        Collect(val, path + (key,))
      elif isinstance(val, list):
        for i, item in enumerate(val):
          Collect(item, path + (f"{key}[{i}]",))

  Collect(ctx["drvCfg"])
  device["gpio"] = gpios


def CollectDma(ctx):
  device = ctx["device"]
  dma = {}

  def Collect(node, path=()):
    if not isinstance(node, dict):
      return

    for key, val in node.items():
      if not path and key in ctx["exclude"]:
        continue
      if key == "dma" and isinstance(val, dict):
        owner = ".".join(path)
        for sig, cfg in val.items():
          name = str(cfg[0])
          ownerSig = f"{owner}.{sig}"
          if name not in dma:
            dma[name] = {}
          else:
            ctx["error"].append(f"[DMA] : multiple drivers sharing DMA {name}: {ownerSig} conflicts with {dma[name]['owner']}")
            continue
          dma[name]["cfg"] = cfg[1]
          dma[name]["owner"] = ownerSig
      elif isinstance(val, dict):
        Collect(val, path + (key,))
      elif isinstance(val, list):
        for i, item in enumerate(val):
          Collect(item, path + (f"{key}[{i}]",))

  Collect(ctx["drvCfg"])
  device["dma"] = dma


def PrepareDrv(ctx):
  ctx["gen"]["DrvAtomic.h"] = None
  CollectGpio(ctx)
  CollectDma(ctx)
  if "Mc3p" in ctx["drvCfg"]:
    PrepareMc3p(ctx)

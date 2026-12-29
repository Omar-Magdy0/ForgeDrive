from Config import Validate
import Mc3p

PERIPHERALS = {"Mc3p": Mc3p}


def CollectResources(ctx):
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
          resources = claims[key]
          if name in resources:
            kind = key.upper()
            ctx["error"].append(f"[{kind}] : multiple drivers sharing {kind} {name}: {owner} conflicts with {resources[name]['owner']}")
          else:
            resources[name] = {"cfg": cfg if key == "gpio" else cfg[1], "owner": owner}

  for name, cfg in ctx["drvCfg"].items():
    if name not in ctx["exclude"]:
      Collect(cfg, (name,))
  ctx["device"].update(claims)


def ResolveDrvs(ctx, backend):
  for name in ctx["drvCfg"]:
    if name not in ctx["drvs"]:
      ctx["drvs"].append(name)
  ctx["gen"]["DrvAtomic.h"] = None
  Validate(ctx, backend, PERIPHERALS)
  CollectResources(ctx)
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

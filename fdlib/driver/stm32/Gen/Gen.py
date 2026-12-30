import re
from pathlib import Path

from stm32.Gen import Adc, Dev, Encoder, Gpio, Hall, Mc3p, System, Timer, Uart, Usb, Usbxch

PLATFORM_DIR = Path(__file__).resolve().parent.parent
FIELDS = {**Uart.FIELDS, **Gpio.FIELDS, **Hall.FIELDS, **Encoder.FIELDS,
          **Timer.FIELDS, **Usb.FIELDS, **Mc3p.FIELDS}


def ValidateDigitalInputs(ctx):
  device = ctx["device"]
  drivers = ctx["drvCfg"]
  active = drivers.keys() - ctx["exclude"]
  if not active.intersection(("Gpio", "Hall", "Encoder")):
    return
  if device["family"] != "f4" or "System" in ctx["exclude"]:
    raise ValueError("Gpio, Hall and Encoder require STM32F4 System bindings")
  timers = {inst["tim"] for inst in drivers.get("Timer", {}).get("instances", []) if "Timer" in active}
  timers.update(inst["pwm"].get("tim") for inst in drivers.get("Mc3p", {}).get("instances", []) if "Mc3p" in active)
  lines = set()
  for driver in ("Hall", "Encoder", "Gpio"):
    if driver not in active:
      continue
    for inst in drivers[driver]["instances"]:
      gpio = inst["gpio"]
      for signal, pin in gpio.items():
        Gpio.ValidateDigitalPin(device, pin, f"{driver} {signal}")
      if driver == "Hall":
        Hall.Prepare(ctx, inst, timers)
      elif driver == "Encoder":
        Encoder.Prepare(ctx, inst, lines, timers)
      else:
        Gpio.Prepare(device, inst, lines)


def Setup(ctx):
  ctx["directives"] = {"CLK_EN": System.EnClk, "IRQ_BIND": System.BindIrq, "IRQ_EN": System.EnIrq}
  if "System" not in ctx["exclude"]:
    ctx["postRender"] = Gpio.EmitGpio
    ctx["postDirectives"] = System.EmitSystem
  Dev.LoadPeripherals(ctx)
  ValidateDigitalInputs(ctx)
  Adc.Setup(ctx)
  Timer.Setup(ctx)
  Uart.Setup(ctx)
  ctx["device"]["busClkGetter"] = Dev.BUS_CLK_GETTER
  ctx["device"]["busPscGetter"] = Dev.BUS_PSC_GETTER
  ctx["genSearchDir"].append(f"{PLATFORM_DIR}/stm32{(ctx['device']['family']).lower()}")
  ctx["gen"]["Fd_Linker.ld"] = None
  ctx["gen"]["Fd_Linker.cmake"] = None
  ctx["gen"]["stm32f4xx_hal_conf.h"] = None
  Usb.Setup(ctx)


DMA_RE = {
  "stream": re.compile(r"DMA(?P<dma>\d+)_STREAM(?P<stream>\d+)_CH(?P<channel>\d+)"),
  "channel": re.compile(r"DMA(?P<dma>\d+)_CH(?P<channel>\d+)"),
}


def ParseDma(cfg, arch):
  name, priority = cfg
  match = DMA_RE[arch].fullmatch(name)

  if match is None:
    raise ValueError(f"Invalid {arch} DMA identifier: {name}")

  fields = match.groupdict()
  if arch == "stream":
    irqName = f"DMA{fields['dma']}_Stream{fields['stream']}"
  else:
    irqName = f"DMA{fields['dma']}_Channel{fields['channel']}"

  return {
    "irqName": irqName,
    "dma": f"DMA{fields['dma']}",
    "irqFlagNum": (fields.get("stream") if fields.get("stream") is not None else fields["channel"]),
    "stream": (f"LL_DMA_STREAM_{fields['stream']}" if fields.get("stream") is not None else None),
    "channel": f"LL_DMA_CHANNEL_{fields['channel']}",
    "prio": f"LL_DMA_PRIORITY_{priority.upper()}",
  }


def RegisterMacros(ctx):
  env = ctx["env"]
  env.globals["ParseDma"] = ParseDma

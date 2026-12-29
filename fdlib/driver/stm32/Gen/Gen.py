import re
from pathlib import Path
from CParse import ExtractMacros, ParseHdr
from Config import Field


PLATFORM_DIR = Path(__file__).resolve().parent.parent
BUS_ROOTS = {"APB1PERIPH_BASE": "APB1", "APB2PERIPH_BASE": "APB2", "AHB1PERIPH_BASE": "AHB1", "AHB2PERIPH_BASE": "AHB2", "AHB3PERIPH_BASE": "AHB3"}
BUS_CLK_GETTER = {"APB1": "HAL_RCC_GetPCLK1Freq", "APB2": "HAL_RCC_GetPCLK2Freq", "AHB1": "HAL_RCC_GetHCLKFreq", "AHB2": "HAL_RCC_GetHCLKFreq", "AHB3": "HAL_RCC_GetHCLKFreq"}
BUS_PSC_GETTER = {"APB1": ("LL_RCC_GetAPB1Prescaler", "LL_RCC_APB1_DIV_1"), "APB2": ("LL_RCC_GetAPB2Prescaler", "LL_RCC_APB2_DIV_1")}
GPIO_SPEED = {"low": "LOW", "medium": "MEDIUM", "high": "HIGH", "veryHigh": "VERY_HIGH"}
GPIO_MODE = {"AF": "LL_GPIO_MODE_ALTERNATE", "IN": "LL_GPIO_MODE_INPUT", "OUT": "LL_GPIO_MODE_OUTPUT", "AN": "LL_GPIO_MODE_ANALOG"}
OUTPUT_TYPE = {None: "LL_GPIO_OUTPUT_PUSHPULL", "PP": "LL_GPIO_OUTPUT_PUSHPULL", "OD": "LL_GPIO_OUTPUT_OPENDRAIN"}
PULL_TYPE = {None: "LL_GPIO_PULL_NO", "PU": "LL_GPIO_PULL_UP", "PD": "LL_GPIO_PULL_DOWN"}
DMA_RE = {"stream": re.compile(r"DMA(?P<dma>\d+)_STREAM(?P<stream>\d+)_CH(?P<channel>\d+)"), "channel": re.compile(r"DMA(?P<dma>\d+)_CH(?P<channel>\d+)")}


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


def InitGpio(pinCfg, initial=None):
  port, pin, modeExpr, pull, speed = pinCfg
  # Resolve portable values into STM32 LL expressions.
  parts = modeExpr.split("_")
  mode = parts[0]
  af = None
  if mode.startswith("AF"):
    af = int(mode[2:])
    mode = mode[:2]
  outType = parts[1] if len(parts) > 1 and mode == "OUT" else None

  portExpr = f"GPIO{port}"
  pinExpr = f"LL_GPIO_PIN_{pin}"
  speedExpr = f"LL_GPIO_SPEED_FREQ_{GPIO_SPEED[speed or 'low']}"
  modeExpr = GPIO_MODE[mode]
  outExpr = OUTPUT_TYPE[outType]
  pullExpr = PULL_TYPE[pull]
  afExpr = f"LL_GPIO_AF_{af}"

  preload = ""
  if initial is not None:
    preload = f"{portExpr}->BSRR = {pinExpr}" + (";" if initial else " << 16;") + "\n        "
  return f"""
    {{
        __FDGEN__CLK_EN({portExpr})
        LL_GPIO_InitTypeDef gpioInit = {{0}};
        gpioInit.Pin = {pinExpr};
        gpioInit.Mode = {modeExpr};
        gpioInit.Speed = {speedExpr};
        gpioInit.OutputType = {outExpr};
        gpioInit.Pull = {pullExpr};
        {f"gpioInit.Alternate = {afExpr};" if af is not None else ""}
        {preload}LL_GPIO_Init({portExpr}, &gpioInit);
    }}
    """


FIELDS = {
  "Uart.instances.uart": Field(int, "Peripheral number", 1, 6),
  "Uart.instances.irq": Field(dict, "Priority map with uart"),
  "Uart.instances.gpio": Field(dict, "TX and RX pin map"),
  "Uart.instances.dma": Field(dict, "TX and RX stream and priority map"),
  "Gpio.instances.gpio": Field(dict, "Single pin map with pin"),
  "Gpio.instances.irq": Field(dict, "Priority map with gpio for interrupt inputs", default={}),
  "Hall.instances.gpio": Field(dict, "Input pins a, b and c"),
  "Hall.instances.irq": Field(dict, "Priority map with hall"),
  "Encoder.instances.tim": Field(int, "Encoder timer", 1, 5),
  "Encoder.instances.gpio": Field(dict, "Timer inputs a and b and optional index z"),
  "Encoder.instances.irq": Field(dict, "Priority map with index when configured", default={}),
  "Encoder.instances.filter": Field(int, "Timer input filter code", 0, 15, 0),
  "Encoder.instances.inverted": Field(bool, "Invert phase A", default=False),
  "Timer.instances.tim": Field(int, "Timer number", 1),
  "Timer.instances.irq": Field(dict, "Priority map with tim"),
  "Usb.vid": Field(int, "Vendor ID", 0, 65535),
  "Usb.pid": Field(int, "Product ID", 0, 65535),
  "Usb.langIdString": Field(int, "Language ID", 0, 65535),
  "Usb.manufacturerString": Field(str, "Manufacturer descriptor"),
  "Usb.product": Field(str, "Product descriptor"),
  "Usb.configuration": Field(str, "Configuration descriptor"),
  "Usb.interface": Field(str, "Interface descriptor"),
  "Usb.gpio": Field(dict, "DP and DM signal pin map"),
  "Usb.irq": Field(dict, "Priority map with usb"),
  "Mc3p.currentSensing.calSplLog2": Field(int, "Base-2 log of calibration sample count", 0, 20, 10),
  "Mc3p.instances.irq": Field(dict, "Priority map with bg, tim and sync"),
}

PERIPH_EXCLUDE = {"FLASH", "FLASH_R"}


def ResolvePeriphClk(name, macros, seen=None):
  seen = set() if seen is None else seen
  if name in seen or name not in macros:
    return None
  if name in BUS_ROOTS:
    return BUS_ROOTS[name]

  seen.add(name)
  for ref in re.findall(r"\b[A-Za-z_]\w*\b", macros[name]):
    bus = ResolvePeriphClk(ref, macros, seen.copy())
    if bus is not None:
      return bus
  return None


def MatchIrq(ctx, irq, loc="<unknown>"):
  irqs = ctx["device"]["irq"]

  # Prefer an exact match.
  if irq in irqs:
    return irq
  # Fall back to substring matching.
  matches = [name for name in irqs if irq in name]

  if not matches:
    ctx.setdefault("error", []).append(f"{loc}: unknown IRQ '{irq}'")
    return None

  if len(matches) > 1:
    ctx.setdefault("error", []).append(f"{loc}: ambiguous IRQ '{irq}', matches: {', '.join(matches)}")
    return None

  return matches[0]


def EnClk(ctx, loc, periph):
  clocks = ctx["device"].setdefault("clkEn", [])
  if periph not in clocks:
    clocks.append(periph)


def BindIrq(ctx, loc, irqName, handler):
  irq = MatchIrq(ctx, irqName, loc)
  bindings = ctx["device"].setdefault("irqBind", {})
  bindings.setdefault(irq, []).append(handler)


def EnIrq(ctx, loc, irqName, prio):
  try:
    prio = int(prio)
    irq = MatchIrq(ctx, irqName, loc)
  except ValueError:
    ctx.setdefault("error", []).append(f"{loc}: IRQ '{irqName}': invalid priority '{prio}', expected an integer")
    return
  priorities = ctx["device"].setdefault("irqEn", {})
  priorities[irq] = min(priorities.get(irq, prio), prio)


def EmitSystem(ctx):
  generated = [Path(p) for p in ctx["generated"]]
  systemC = next((p for p in generated if p.name == "System.c"), None)
  systemH = next((p for p in generated if p.name == "System.h"), None)
  if systemC is None or systemH is None:
    ctx.setdefault("error", []).append("FDGEN: System.c or System.h not found in generated files")
    return

  device = ctx["device"]
  code = []

  # CLOCK CODE GENERATED
  code.append("\nvoid SystemPeriphClock_Init(void)\n{\n")
  for periph in device.get("clkEn", []):
    code.append(f"    __HAL_RCC_{periph}_CLK_ENABLE();\n")
  code.append("}\n\n")

  code.append("void SystemNVIC_Init(void)\n{\n")
  for irq, prio in device.get("irqEn", {}).items():
    code.append(f"    NVIC_SetPriority({irq}_IRQn, {prio});\n")
    code.append(f"    NVIC_EnableIRQ({irq}_IRQn);\n")
  code.append("}\n")

  ##Now lets spit out IRQ handlers
  # IRQ HANDLERS
  bindings = device.get("irqBind", {})
  methods = {method for handlers in bindings.values() for method in handlers}

  for method in sorted(methods):
    code.append(f"\nextern void {method}(void);")

  # Emit one handler per resolved IRQ vector
  for irq, handlers in bindings.items():
    code.append(f"\n\nvoid {irq}_IRQHandler(void)\n{{\n")
    for method in handlers:
      code.append(f"    {method}();\n")
    code.append("}\n")

  with open(systemC, "a", encoding="utf-8") as f:
    f.write("".join(code))


def EmitGpio(ctx):
  generated = [Path(p) for p in ctx["generated"]]
  systemC = next((p for p in generated if p.name == "System.c"), None)
  systemH = next((p for p in generated if p.name == "System.h"), None)
  if systemC is None or systemH is None:
    ctx.setdefault("error", []).append("FDGEN: System.c or System.h not found in generated files")
    return
  code = []
  device = ctx["device"]
  code.append("\nvoid SystemGPIO_Init(void)\n{\n")
  for name, data in device["gpio"].items():
    code.append(f"// GPIO {name}  Owner: {data['owner']}\n")
    code.append("   " + InitGpio(data["cfg"], data.get("initial")).strip() + "\n")
  code.append("}\n")
  with open(systemC, "a", encoding="utf-8") as f:
    f.write("".join(code))


def PreparePwm(pwm, label):
  phases = {}
  for phase in "uvw":
    for side in "hl":
      signal = phase + side
      pair = pwm.get(signal)
      if not isinstance(pair, (list, tuple)) or len(pair) != 2:
        raise ValueError(f"{label}: pwm.{signal} requires active level and channel")
    high, channel = pwm[phase + "h"]
    low, complement = pwm[phase + "l"]
    if type(channel) is not int or channel not in (1, 2, 3) or channel in phases:
      raise ValueError(f"{label}: high-side PWM channels must be a permutation of 1, 2, 3.")
    if type(complement) is not int or complement != -channel:
      raise ValueError(f"{label}: pwm.{phase}l must use complementary channel {-channel}.")
    phases[channel] = {"phase": phase, "channel": channel, "high": high, "low": low,
                       "ccmr": 2 if channel == 3 else 1}
  return [phases[channel] for channel in (1, 2, 3)]


# Numeric ADC1 channel and sampling literals exposed by each supported LL backend.
ADC_CAPABILITIES = {"f4": (range(19), (3, 15, 28, 56, 84, 112, 144, 480))}


def PrepareAcquisition(analog, family, label):
  if family not in ADC_CAPABILITIES:
    raise ValueError(f"{label}: unsupported STM32 {family} ADC acquisition.")
  channels, samplingTimes = ADC_CAPABILITIES[family]
  injected = {}
  background = []
  currents = []
  for group in ("bg", "inj"):
    for signal, pair in analog[group].items():
      if not isinstance(pair, (list, tuple)) or len(pair) != 2:
        raise ValueError(f"{label}: {signal} requires channel and sampling cycles")
      channel, cycles = pair
      if type(channel) is not int or channel not in channels:
        raise ValueError(f"{label}: analog.{group}.{signal} unsupported ADC channel {channel!r}")
      if type(cycles) is not int or cycles not in samplingTimes:
        raise ValueError(f"{label}: analog.{group}.{signal} unsupported sampling cycles {cycles!r}")
      entry = {"channel": channel, "cycles": cycles}
      if group == "bg":
        entry["rank"] = len(background) + 1
        background.append(entry)
      else:
        injected[signal] = entry
        if signal.startswith("cs"):
          rank = len(currents) + 1
          phase = signal[-1].upper()
          entry.update(phase=phase, scale="Cs" + phase, calibrationRank=rank, svmRank=rank + 1,
                       calibrationIndex=rank - 1, svmIndex=rank)
          currents.append(entry)
  # Only the reconstruction expression uses phase order. ADC ranks follow insertion order.
  measured = [phase for phase in "UVW" if "cs" + phase.lower() in injected]
  missing = next((phase for phase in "UVW" if phase not in measured), None)
  sequence = "DISABLE" if len(background) == 1 else f"ENABLE_{len(background)}RANKS"
  return {"backgroundSequence": sequence, "background": background, "injected": injected, "currents": currents,
          "measured": measured, "missing": missing,
          "backgroundRanks": len(background), "calibrationRanks": len(currents), "svmRanks": len(currents) + 1}


# F4 direct inputs and PWM outputs. Board/package pin availability remains a board constraint.
TIMER_PINS = {
  1: (1, ("A8", "A9", "A10", "A11")),
  2: (1, ("A0 A5 A15", "A1 B3", "A2 B10", "A3 B11")),
  3: (2, ("A6 B4 C6", "A7 B5 C7", "B0 C8", "B1 C9")),
  4: (2, ("B6 D12", "B7 D13", "B8 D14", "B9 D15")),
  5: (2, ("A0", "A1", "A2", "A3")),
  9: (3, ("A2 E5", "A3 E6")),
  10: (3, ("B8",)),
  11: (3, ("B9",)),
}


# AF, TX pins, RX pins, DMA controller, channel, TX streams, RX streams.
UART_ROUTES = {
  1: (7, "A9 B6", "A10 B7", 2, 4, (7,), (2, 5)),
  2: (7, "A2 D5", "A3 D6", 1, 4, (6,), (5,)),
  3: (7, "B10 C10 D8", "B11 C11 D9", 1, 4, (3,), (1,)),
  4: (8, "A0 C10", "A1 C11", 1, 4, (4,), (2,)),
  5: (8, "C12", "D2", 1, 4, (7,), (0,)),
  6: (8, "C6 G14", "C7 G9", 2, 5, (6, 7), (1, 2)),
}


def ValidateUart(inst):
  number = inst["uart"]
  name = ("UART" if number in (4, 5) else "USART") + str(number)
  priority = inst["irq"].get("uart")
  if type(priority) is not int or not 0 <= priority <= 15:
    raise ValueError("Uart irq.uart must be 0–15")
  af, tx, rx, controller, channel, txStreams, rxStreams = UART_ROUTES[number]
  for key in ("gpio", "dma"):
    if set(inst[key]) != {"tx", "rx"}:
      raise ValueError(f"Uart {key} requires tx and rx")
  for signal, pins, streams in (("tx", tx, txStreams), ("rx", rx, rxStreams)):
    pin = inst["gpio"][signal]
    if not isinstance(pin, (list, tuple)) or len(pin) != 5 or type(pin[1]) is not int or (
        f"{pin[0]}{pin[1]}" not in pins.split() or pin[2] != f"AF{af}_PP" or
        pin[3] not in PULL_TYPE or pin[4] not in GPIO_SPEED):
      raise ValueError(f"Invalid {name} {signal} GPIO")
    dma = inst["dma"][signal]
    if not isinstance(dma, (list, tuple)) or len(dma) != 2 or dma[0] not in {
        f"DMA{controller}_STREAM{s}_CH{channel}" for s in streams} or dma[1] not in (
        "low", "medium", "high", "veryHigh"):
      raise ValueError(f"Invalid {name} {signal} DMA")
  inst["peripheral"] = name
  return name


def ValidateGpio(inst):
  gpio = inst["gpio"]
  pin = gpio.get("pin")
  if set(gpio) != {"pin"} or not isinstance(pin, (list, tuple)) or len(pin) != 5:
    raise ValueError("Gpio requires a single pin tuple")
  inst["mode"] = pin[2]
  if pin[0] == "C" and pin[1] in (13, 14, 15) and inst["mode"] != "IN" and pin[4] not in ("low", None):
    raise ValueError("Gpio PC13–15 outputs require low speed")
  if inst["mode"] == "IN" and (inst["initial"] or pin[4] not in (None, "low")):
    raise ValueError("Gpio input cannot configure an initial level or output speed")


def ValidateDigitalPin(device, pin, owner):
  if not isinstance(pin, (list, tuple)) or len(pin) != 5:
    raise ValueError(f"Invalid {owner} GPIO")
  port, number, mode, pull, speed = pin
  if port not in ("A", "B", "C") or type(number) is not int or number not in range(16) or (
      pull not in PULL_TYPE or (speed is not None and speed not in GPIO_SPEED)):
    raise ValueError(f"Invalid {owner} GPIO")
  package = device["pinCode"].upper()
  if package not in ("C", "R", "V", "Z", "I", "X"):
    raise ValueError(f"Unsupported digital pin package on {device['name']}")
  if (port == "C" and number < 13 and package in ("C", "X")) or (
      port == "B" and number == 11 and device["product"] in ("401", "411")):
    raise ValueError(f"Unavailable GPIO {port}{number} on {device['name']}")


def BindExti(device, inst, signals, irq, lines):
  if set(inst["irq"]) != ({irq} if signals else set()):
    raise ValueError(f"Invalid {inst['name']} IRQ configuration")
  if not signals:
    return
  priority = inst["irq"][irq]
  if type(priority) is not int or priority not in range(16):
    raise ValueError(f"Invalid {inst['name']} IRQ priority")
  inst["vectors"] = []
  inst["mask"] = 0
  for signal in signals:
    _, number, mode, _, _ = inst["gpio"][signal]
    if mode != "IN" or number in lines:
      raise ValueError(f"Invalid or conflicting EXTI line {number}")
    lines.add(number)
    inst["mask"] |= 1 << number
    vector = f"EXTI{number}" if number < 5 else "EXTI9_5" if number < 10 else "EXTI15_10"
    if vector not in device["irq"]:
      raise ValueError(f"Unsupported IRQ {vector}")
    if vector not in inst["vectors"]:
      inst["vectors"].append(vector)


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
        ValidateDigitalPin(device, pin, f"{driver} {signal}")
      if driver == "Hall":
        if set(gpio) != set("abc"):
          raise ValueError("Hall requires GPIO abc")
        BindExti(device, inst, "abc", "hall", lines)
      elif driver == "Encoder":
        signals = "abz" if inst["index"] else "ab"
        if set(gpio) != set(signals):
          raise ValueError(f"Encoder requires GPIO {signals}")
        tim = inst["tim"]
        if tim in timers or f"TIM{tim}_BASE" not in ctx["devDef"]["macros"]:
          raise ValueError(f"Encoder TIM{tim} unavailable or already allocated")
        timers.add(tim)
        af, routes = TIMER_PINS[tim]
        for channel, signal in enumerate("ab"):
          port, number, mode, _, _ = gpio[signal]
          if mode != f"AF{af}_PP" or f"{port}{number}" not in routes[channel].split():
            raise ValueError(f"Invalid Encoder TIM{tim} channel {signal} GPIO")
        BindExti(device, inst, "z" if inst["index"] else "", "index", lines)
      else:
        if inst["mode"] != "IN":
          port, number = gpio["pin"][:2]
          device["gpio"][f"{port}{number}"]["initial"] = inst["initial"]
        BindExti(device, inst, ["pin"] if inst["trigger"] != "none" else [], "gpio", lines)


def ValidateTimer(inst, device):
  tim = inst["tim"]
  name = f"TIM{tim}"
  if device["family"] != "f4" or tim not in TIMER_PINS or name not in {p["name"] for p in device["periph"]}:
    raise ValueError(f"Unsupported Timer {name}")
  priority = inst["irq"].get("tim")
  if type(priority) is not int or not 0 <= priority <= 15:
    raise ValueError("Timer irq.tim must be 0–15")
  vector = {1: "TIM1_UP_TIM10", 9: "TIM1_BRK_TIM9", 10: "TIM1_UP_TIM10", 11: "TIM1_TRG_COM_TIM11"}
  inst["vectors"] = [vector.get(tim, name)]
  if tim == 1 and inst["channels"]:
    inst["vectors"].append("TIM1_CC")
  if not set(inst["vectors"]) <= set(device["irq"]):
    raise ValueError(f"Unsupported {name} interrupt routing")
  inst["advanced"] = tim == 1
  af, pins = TIMER_PINS[tim]
  for ch in inst["channels"]:
    number = ch["channel"]
    if number > len(pins):
      raise ValueError(f"Unsupported {name} channel {number}")
    gpio = ch.get("gpio", {})
    if ch["mode"] == "compare":
      if gpio:
        raise ValueError("Internal compare requires no GPIO")
    else:
      pin = gpio.get("pin") if isinstance(gpio, dict) else None
      if not isinstance(pin, (list, tuple)) or len(pin) != 5 or len(gpio) != 1 or type(pin[1]) is not int or (
          f"{pin[0]}{pin[1]}" not in pins[number - 1].split() or pin[2] != f"AF{af}_PP" or
          pin[3] not in PULL_TYPE or pin[4] not in GPIO_SPEED):
        raise ValueError(f"Invalid {name} channel {number} GPIO")
    ch["mask"] = 1 << number
    ch["enable"] = 1 << (4 * (number - 1))
    ch["shift"] = 8 * ((number - 1) % 2)
    ch["ccmr"] = 1 if number <= 2 else 2
    ch["configuration"] = (1 | (ch["divider"].bit_length() - 1) << 2 | ch["filter"] << 4
                           if ch["mode"] == "capture" else 0x60 if ch["mode"] == "pwm" else 0)


def ValidateAdcCommon(cfg, ctx):
  device = ctx["device"]
  if device["family"] != "f4":
    raise ValueError("AdcCommon requires STM32F4")
  if "simulatedMv" in cfg or "inputMv" in cfg:
    raise ValueError("AdcCommon simulation fields require Host")
  if cfg["source"] == "vrefPlus":
    # Only accept packages with a separately bonded reference pin.
    packages = {"401": "V", "411": "V", "446": "VZ",
                "405": "VZI", "407": "VZI", "415": "VZI", "417": "VZI"}
    if device["pinCode"].upper() not in packages.get(device["product"], ""):
      raise ValueError("AdcCommon vrefPlus requires a supported dedicated VREF+ pin")
  if cfg["source"] == "channel":
    if "System" in ctx["exclude"]:
      raise ValueError("AdcCommon channel requires System GPIO initialization")
    pin = {"adc": cfg["adc"], "channels": [cfg["channel"]]}
    ValidateAdc(pin, ctx)
    reference = pin["gpio"][str(cfg["channel"])]
    if device["pinCode"].upper() == "X" and reference[0] == "C":
      raise ValueError("AdcCommon PC reference requires a specific package code")
    cfg["gpio"] = {"reference": reference}


def ValidateAdc(inst, ctx):
  number = inst["adc"]
  if ctx["device"]["family"] != "f4":
    raise ValueError(f"Unsupported ADC{number}")
  device = ctx["device"]
  package = device["pinCode"].upper()
  pins = [("A", ch) for ch in range(8)] + [("B", 0), ("B", 1)] + [("C", ch) for ch in range(6)]
  if number == 3:
    pins[4:10] = [("F", ch) for ch in (6, 7, 8, 9, 10, 3)]
    pins[14:16] = [("F", 4), ("F", 5)]
  for channel in inst["channels"]:
    port, pin = pins[channel]
    if port == "C" and package == "C" and device["product"] in ("401", "411"):
      raise ValueError(f"ADC{number} channel {channel}: PC{pin} unavailable on {device['name']}")
    if port == "F" and (package not in ("Z", "I") or device["product"] not in ("405", "407", "415", "417", "446")):
      raise ValueError(f"ADC{number} channel {channel}: PF{pin} unavailable on {device['name']}")
  inst["gpio"] = {str(ch): (*pins[ch], "AN", None, "low") for ch in inst["channels"]}


def ValidateMc3p(inst, cfg, device):
  label = f"MC3P {inst['name']}"
  sensing = cfg["currentSensing"]
  topology = sensing["topology"]
  if topology not in ("twoInline", "twoShunt", "threeShunt"):
    raise ValueError(f"{label}: unsupported STM32 topology {topology!r}. Use twoInline, twoShunt or threeShunt.")
  if type(inst["pwm"].get("tim")) is not int or inst["pwm"]["tim"] != 1:
    raise ValueError(f"{label}: injected acquisition requires TIM1 TRGO.")
  if type(inst["analog"].get("adc")) is not int or inst["analog"]["adc"] != 1:
    raise ValueError(f"{label}: reference calibration requires ADC1.")
  if cfg["adcRes"] != 12:
    raise ValueError(f"{label}: acquisition requires 12-bit ADC resolution.")
  inst["pwmChannels"] = PreparePwm(inst["pwm"], label)
  # Initialization and duty writes retain the original U, V, W order.
  inst["pwmByPhase"] = sorted(inst["pwmChannels"], key=lambda output: output["phase"])
  inj = inst["analog"]["inj"]
  required = {"vsbus", "vsu", "vsv", "vsw"}
  currents = set(inj) - required
  if not required <= set(inj) or not currents <= {"csu", "csv", "csw"} or len(currents) != (3 if topology == "threeShunt" else 2):
    raise ValueError(f"{label}: expected vsbus, vsu, vsv, vsw and the phase currents required by {topology}.")
  bg = inst["analog"].get("bg", {})
  if not isinstance(bg, dict) or not 1 <= len(bg) <= 8:
    raise ValueError(f"{label}: analog.bg must contain 1 to 8 background channels for bgData.")
  inst["acquisition"] = PrepareAcquisition(inst["analog"], device["family"], label)
  if inst.get("dma", {}).get("bg", [None])[0] not in ("DMA2_STREAM0_CH0", "DMA2_STREAM4_CH0"):
    raise ValueError(f"{label}: ADC1 background DMA requires DMA2_STREAM0_CH0 or DMA2_STREAM4_CH0.")


def ValidateUsbxch(inst):
  header = PLATFORM_DIR.parents[2] / "thirdparty/stm32/usbd/Class/XCH/Inc/usbd_xch.h"
  packetSize = int(ExtractMacros(header.read_text(encoding="utf-8"))["XCH_OUT_MPS"].rstrip("Uu"), 0)
  for field, minimum in (("txBufSz", 2), ("rxBufSz", packetSize + 1)):
    if not minimum <= inst[field] <= 65535:
      raise ValueError(f"Usbxch {inst['name']}: {field} must be between {minimum} and 65535 bytes.")


def Setup(ctx):
  ctx["directives"] = {"CLK_EN": EnClk, "IRQ_BIND": BindIrq, "IRQ_EN": EnIrq}
  if "System" not in ctx["exclude"]:
    ctx["postRender"] = EmitGpio
    ctx["postDirectives"] = EmitSystem
  device = ctx["device"]
  # parse CMSIS headers for device information
  family = device["family"].upper()
  header = (f"stm32{device['family'][0]}{device['product']}x{device['densityCode']}.h").lower()
  ctx["devDef"] = ParseHdr(ctx["cmsisDir"] / f"Device/ST/STM32{family}xx/Include" / header)
  ctx["device"]["irq"] = [name.removesuffix("_IRQn") for name in ctx["devDef"]["enums"].get("IRQn_Type", [])]
  ctx["device"]["periph"] = [
    {"name": name, "bus": bus}
    for macro in ctx["devDef"]["macros"]
    if macro.endswith("_BASE")
    if (name := macro.removesuffix("_BASE")) not in {b.removesuffix("_BASE") for b in BUS_ROOTS}
    if name not in PERIPH_EXCLUDE
    if not re.fullmatch(r"DMA\d+_Stream\d+", name)
    if (bus := ResolvePeriphClk(macro, ctx["devDef"]["macros"])) is not None
  ]
  ValidateDigitalInputs(ctx)
  common = ctx["drvCfg"].get("AdcCommon", {})
  if "AdcCommon" not in ctx["exclude"] and common.get("source") == "channel":
    if f"ADC{common['adc']}_BASE" not in ctx["devDef"]["macros"]:
      raise ValueError(f"Unsupported ADC{common['adc']} for AdcCommon")
  for number in device["adc"]:
    if f"ADC{number}_BASE" not in ctx["devDef"]["macros"]:
      raise ValueError(f"Unsupported ADC{number}")
  if "Timer" not in ctx["exclude"]:
    for inst in ctx["drvCfg"].get("Timer", {}).get("instances", []):
      ValidateTimer(inst, device)
  if "Uart" not in ctx["exclude"]:
    for inst in ctx["drvCfg"].get("Uart", {}).get("instances", []):
      name = inst["peripheral"]
      if device["family"] != "f4" or name not in device["irq"] or name not in {p["name"] for p in device["periph"]}:
        raise ValueError(f"Unsupported Uart {name}")
  ctx["device"]["busClkGetter"] = BUS_CLK_GETTER
  ctx["device"]["busPscGetter"] = BUS_PSC_GETTER
  # path and search additions
  ctx["genSearchDir"].append(f"{PLATFORM_DIR}/stm32{(ctx['device']['family']).lower()}")
  ctx["gen"]["stm32f4xx_hal_conf.h"] = None
  if "Usb" in ctx["drvCfg"] and "Usb" not in ctx["exclude"]:
    ctx["gen"].update({"usbd/usbd_conf.c": "usbd/usbd_conf.c", "usbd/usbd_conf.h": "usbd/usbd_conf.h", "usbd/usbd_desc.c": "usbd/usbd_desc.c", "usbd/usbd_desc.h": "usbd/usbd_desc.h"})


def RegisterMacros(ctx):
  env = ctx["env"]
  env.globals["ParseDma"] = ParseDma

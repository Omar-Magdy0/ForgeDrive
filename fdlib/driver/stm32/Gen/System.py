from pathlib import Path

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

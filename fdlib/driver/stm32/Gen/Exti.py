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

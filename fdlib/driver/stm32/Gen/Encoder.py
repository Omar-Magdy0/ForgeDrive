from stm32.Gen import Dev, Exti

from Config import Field

FIELDS = {
  "Encoder.instances.tim": Field(int, "Encoder timer", 1, 5),
  "Encoder.instances.gpio": Field(dict, "Timer inputs a and b and optional index z"),
  "Encoder.instances.irq": Field(dict, "Priority map with index when configured", default={}),
  "Encoder.instances.filter": Field(int, "Timer input filter code", 0, 15, 0),
  "Encoder.instances.inverted": Field(bool, "Invert phase A", default=False),
}


def Prepare(ctx, inst, lines, timers):
  device = ctx["device"]
  gpio = inst["gpio"]
  signals = "abz" if inst["index"] else "ab"
  if set(gpio) != set(signals):
    raise ValueError(f"Encoder requires GPIO {signals}")
  tim = inst["tim"]
  if tim in timers or f"TIM{tim}_BASE" not in ctx["devDef"]["macros"]:
    raise ValueError(f"Encoder TIM{tim} unavailable or already allocated")
  timers.add(tim)
  af, routes = Dev.TIMER_PINS[tim]
  for channel, signal in enumerate("ab"):
    port, number, mode, _, _ = gpio[signal]
    if mode != f"AF{af}_PP" or f"{port}{number}" not in routes[channel].split():
      raise ValueError(f"Invalid Encoder TIM{tim} channel {signal} GPIO")
  Exti.BindExti(device, inst, "z" if inst["index"] else "", "index", lines)

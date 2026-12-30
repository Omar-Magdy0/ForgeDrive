from stm32.Gen import Dev
from Config import Field

FIELDS = {
  "Hall.instances.tim": Field(int, "Hall timer", 2, 5),
  "Hall.instances.gpio": Field(dict, "Channels 1, 2 and 3 in abc order"),
  "Hall.instances.irq": Field(dict, "Priority map with hall"),
}

# IC1F, CKD=DIV1. Each pair gives the sample divisor and consecutive samples.
FILTERS = [(1, 2), (1, 4), (1, 8), (2, 6), (2, 8), (4, 6), (4, 8),
           (8, 6), (8, 8), (16, 5), (16, 6), (16, 8), (32, 5), (32, 6), (32, 8)]


def Prepare(ctx, inst, timers):
  tim = inst["tim"]
  name = f"TIM{tim}"
  if tim in timers or name not in ctx["device"]["irq"] or f"{name}_BASE" not in ctx["devDef"]["macros"]:
    raise ValueError(f"Hall {name} unavailable or already allocated")
  timers.add(tim)
  priority = inst["irq"].get("hall")
  if set(inst["irq"]) != {"hall"} or type(priority) is not int or not 0 <= priority <= 15:
    raise ValueError("Hall irq.hall must be 0–15")
  gpio = inst["gpio"]
  if set(gpio) != set("abc"):
    raise ValueError("Hall requires GPIO abc")
  af, routes = Dev.TIMER_PINS[tim]
  for channel, signal in enumerate("abc", 1):
    port, number, mode, _, _ = gpio[signal]
    if f"{port}{number}" not in routes[channel - 1].split() or mode != f"AF{af}_PP":
      raise ValueError(f"Invalid Hall {name} channel {channel} GPIO")
  inst["icFilter"] = 0
  if inst["filterNs"]:
    for code, (divisor, samples) in enumerate(FILTERS, 1):
      if round(divisor * samples * 1000 / 84) == inst["filterNs"]:
        inst["icFilter"] = code
        break
    else:
      raise ValueError("Unsupported Hall filterNs at 84 MHz")

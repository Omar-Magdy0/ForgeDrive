from stm32.Gen.Dev import TIMER_PINS
from stm32.Gen.Gpio import GPIO_SPEED, PULL_TYPE
from Config import Field

FIELDS = {
  "Timer.instances.tim": Field(int, "Timer number", 1),
  "Timer.instances.irq": Field(dict, "Priority map with tim"),
}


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


def Setup(ctx):
  device = ctx["device"]
  if "Timer" not in ctx["exclude"]:
    for inst in ctx["drvCfg"].get("Timer", {}).get("instances", []):
      ValidateTimer(inst, device)

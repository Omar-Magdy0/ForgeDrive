from stm32.Gen import Exti

from Config import Field

FIELDS = {
  "Hall.instances.gpio": Field(dict, "Input pins a, b and c"),
  "Hall.instances.irq": Field(dict, "Priority map with hall"),
}


def Prepare(device, inst, lines):
  gpio = inst["gpio"]
  if set(gpio) != set("abc"):
    raise ValueError("Hall requires GPIO abc")
  Exti.BindExti(device, inst, "abc", "hall", lines)

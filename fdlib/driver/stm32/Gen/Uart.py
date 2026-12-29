from stm32.Gen.Dev import UART_ROUTES
from stm32.Gen.Gpio import GPIO_SPEED, PULL_TYPE
from Config import Field

FIELDS = {
  "Uart.instances.uart": Field(int, "Peripheral number", 1, 6),
  "Uart.instances.irq": Field(dict, "Priority map with uart"),
  "Uart.instances.gpio": Field(dict, "TX and RX pin map"),
  "Uart.instances.dma": Field(dict, "TX and RX stream and priority map"),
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


def Setup(ctx):
  device = ctx["device"]
  if "Uart" not in ctx["exclude"]:
    for inst in ctx["drvCfg"].get("Uart", {}).get("instances", []):
      name = inst["peripheral"]
      if device["family"] != "f4" or name not in device["irq"] or name not in {p["name"] for p in device["periph"]}:
        raise ValueError(f"Unsupported Uart {name}")

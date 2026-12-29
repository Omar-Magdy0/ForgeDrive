from pathlib import Path

from Config import Field
from stm32.Gen import Exti

FIELDS = {
  "Gpio.instances.gpio": Field(dict, "Single pin map with pin"),
  "Gpio.instances.irq": Field(dict, "Priority map with gpio for interrupt inputs", default={}),
}


GPIO_SPEED = {"low": "LOW", "medium": "MEDIUM", "high": "HIGH", "veryHigh": "VERY_HIGH"}
GPIO_MODE = {"AF": "LL_GPIO_MODE_ALTERNATE", "IN": "LL_GPIO_MODE_INPUT", "OUT": "LL_GPIO_MODE_OUTPUT", "AN": "LL_GPIO_MODE_ANALOG"}
OUTPUT_TYPE = {None: "LL_GPIO_OUTPUT_PUSHPULL", "PP": "LL_GPIO_OUTPUT_PUSHPULL", "OD": "LL_GPIO_OUTPUT_OPENDRAIN"}
PULL_TYPE = {None: "LL_GPIO_PULL_NO", "PU": "LL_GPIO_PULL_UP", "PD": "LL_GPIO_PULL_DOWN"}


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


def Prepare(device, inst, lines):
  gpio = inst["gpio"]
  if inst["mode"] != "IN":
    port, number = gpio["pin"][:2]
    device["gpio"][f"{port}{number}"]["initial"] = inst["initial"]
  Exti.BindExti(device, inst, ["pin"] if inst["trigger"] != "none" else [], "gpio", lines)

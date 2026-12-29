import re

from CParse import ParseHdr

STM32_FAMILIES = {
  # Original mainstream families
  "STM32F0": {"cpuCore": "CORTEX_M0", "cpuArch": "ARMV6_M", "fpu": None, "hasDsp": False, "hasMpu": False, "dmaArch": "channel"},
  "STM32F1": {"cpuCore": "CORTEX_M3", "cpuArch": "ARMV7_M", "fpu": None, "hasDsp": False, "hasMpu": True, "dmaArch": "channel"},
  "STM32F2": {"cpuCore": "CORTEX_M3", "cpuArch": "ARMV7_M", "fpu": None, "hasDsp": False, "hasMpu": True, "dmaArch": "stream"},
  "STM32F3": {"cpuCore": "CORTEX_M4", "cpuArch": "ARMV7E_M", "fpu": "FPV4_SP_D16", "hasDsp": True, "hasMpu": True, "dmaArch": "channel"},
  "STM32F4": {"cpuCore": "CORTEX_M4", "cpuArch": "ARMV7E_M", "fpu": "FPV4_SP_D16", "hasDsp": True, "hasMpu": True, "dmaArch": "stream"},
  "STM32F7": {"cpuCore": "CORTEX_M7", "cpuArch": "ARMV7E_M", "fpu": "FPV5_SP_D16", "hasDsp": True, "hasMpu": True, "dmaArch": "stream"},
  # Low-power families
  "STM32L0": {"cpuCore": "CORTEX_M0_PLUS", "cpuArch": "ARMV6_M", "fpu": None, "hasDsp": False, "hasMpu": False},
  "STM32L1": {"cpuCore": "CORTEX_M3", "cpuArch": "ARMV7_M", "fpu": None, "hasDsp": False, "hasMpu": True},
  "STM32L4": {"cpuCore": "CORTEX_M4", "cpuArch": "ARMV7E_M", "fpu": "FPV4_SP_D16", "hasDsp": True, "hasMpu": True},
  "STM32L4_PLUS": {"cpuCore": "CORTEX_M4", "cpuArch": "ARMV7E_M", "fpu": "FPV4_SP_D16", "hasDsp": True, "hasMpu": True},
  # Modern mainstream families
  "STM32C0": {"cpuCore": "CORTEX_M0_PLUS", "cpuArch": "ARMV6_M", "fpu": None, "hasDsp": False, "hasMpu": False},
  "STM32G0": {"cpuCore": "CORTEX_M0_PLUS", "cpuArch": "ARMV6_M", "fpu": None, "hasDsp": False, "hasMpu": False},
  "STM32G4": {"cpuCore": "CORTEX_M4", "cpuArch": "ARMV7E_M", "fpu": "FPV4_SP_D16", "hasDsp": True, "hasMpu": True},
  # Modern security-capable families
  "STM32L5": {"cpuCore": "CORTEX_M33", "cpuArch": "ARMV8_M_MAIN", "fpu": "FPV5_SP_D16", "hasDsp": True, "hasMpu": True, "hasTrustZone": True},
  "STM32U0": {"cpuCore": "CORTEX_M0_PLUS", "cpuArch": "ARMV6_M", "fpu": None, "hasDsp": False, "hasMpu": False},
  "STM32U3": {"cpuCore": "CORTEX_M33", "cpuArch": "ARMV8_M_MAIN", "fpu": "FPV5_SP_D16", "hasDsp": True, "hasMpu": True, "hasTrustZone": True},
  "STM32U5": {"cpuCore": "CORTEX_M33", "cpuArch": "ARMV8_M_MAIN", "fpu": "FPV5_SP_D16", "hasDsp": True, "hasMpu": True, "hasTrustZone": True},
  "STM32H5": {"cpuCore": "CORTEX_M33", "cpuArch": "ARMV8_M_MAIN", "fpu": "FPV5_SP_D16", "hasDsp": True, "hasMpu": True, "hasTrustZone": True},
}


def LoadDevMeta(ctx):
  device = ctx["device"]
  match = re.fullmatch(r"STM32([A-Z])(\d)(\d{2})([A-Z])([A-Z0-9]+)", device["name"], re.I)
  if not match:
    ctx.setdefault("error", []).append(f"Unsupported STM32 device name: {device['name']}")
    return
  letter, series, product, pinCode, density = match.groups()
  device.update(family=f"{letter}{series}", product=f"{series}{product}", pinCode=pinCode, densityCode=density)
  family = ("STM32" + device["family"]).upper()
  familyMeta = STM32_FAMILIES.get(family)
  if familyMeta is None:
    ctx["error"].append(f"Unsupported STM32 family: {family}")
    return

  device.update(familyMeta)
  device["vendor"] = "STMicroelectronics"
  device["hasFpu"] = device.get("fpu") is not None
  device["cpuWordBits"] = 32


BUS_ROOTS = {"APB1PERIPH_BASE": "APB1", "APB2PERIPH_BASE": "APB2", "AHB1PERIPH_BASE": "AHB1", "AHB2PERIPH_BASE": "AHB2", "AHB3PERIPH_BASE": "AHB3"}
BUS_CLK_GETTER = {"APB1": "HAL_RCC_GetPCLK1Freq", "APB2": "HAL_RCC_GetPCLK2Freq", "AHB1": "HAL_RCC_GetHCLKFreq", "AHB2": "HAL_RCC_GetHCLKFreq", "AHB3": "HAL_RCC_GetHCLKFreq"}
BUS_PSC_GETTER = {"APB1": ("LL_RCC_GetAPB1Prescaler", "LL_RCC_APB1_DIV_1"), "APB2": ("LL_RCC_GetAPB2Prescaler", "LL_RCC_APB2_DIV_1")}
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


def LoadPeripherals(ctx):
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

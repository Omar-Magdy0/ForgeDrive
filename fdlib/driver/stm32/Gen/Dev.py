import re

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

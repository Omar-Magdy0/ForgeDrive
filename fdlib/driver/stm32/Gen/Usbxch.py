from pathlib import Path

from CParse import ExtractMacros

PLATFORM_DIR = Path(__file__).resolve().parent.parent


def ValidateUsbxch(inst):
  header = PLATFORM_DIR.parents[2] / "thirdparty/stm32/usbd/Class/XCH/Inc/usbd_xch.h"
  packetSize = int(ExtractMacros(header.read_text(encoding="utf-8"))["XCH_OUT_MPS"].rstrip("Uu"), 0)
  for field, minimum in (("txBufSz", 2), ("rxBufSz", packetSize + 1)):
    if not minimum <= inst[field] <= 65535:
      raise ValueError(f"Usbxch {inst['name']}: {field} must be between {minimum} and 65535 bytes.")

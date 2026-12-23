"""FDGEN inputs for the single USB FS control link."""


def configure(settings, device):
  if "usb" in settings or "usbxch" in settings:
    raise ValueError("USB FS is already reserved by the procedure")
  settings["usbxch"] = {"instances": [{"name": "Link", "tx_bufsize": 512, "rx_bufsize": 512}]}
  if device == "host":
    return
  settings["usb"] = {
    "vid": 0xFFFF, "pid": 0x0002, "langid_string": 0x0409, "class": "usbxch",
    "manufacturer_string": "ForgeDrive", "product": "Dvp USB", "configuration": "Dvp", "interface": "Bulk",
    "gpio": {"dp": ("A", 11, "AF10_PP", None, "very_high"), "dm": ("A", 12, "AF10_PP", None, "very_high")},
    "irq": {"usb": 6},
  }

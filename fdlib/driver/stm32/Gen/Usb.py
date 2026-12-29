from Config import Field

FIELDS = {
  "Usb.vid": Field(int, "Vendor ID", 0, 65535),
  "Usb.pid": Field(int, "Product ID", 0, 65535),
  "Usb.langIdString": Field(int, "Language ID", 0, 65535),
  "Usb.manufacturerString": Field(str, "Manufacturer descriptor"),
  "Usb.product": Field(str, "Product descriptor"),
  "Usb.configuration": Field(str, "Configuration descriptor"),
  "Usb.interface": Field(str, "Interface descriptor"),
  "Usb.gpio": Field(dict, "DP and DM signal pin map"),
  "Usb.irq": Field(dict, "Priority map with usb"),
}


def Setup(ctx):
  if "Usb" in ctx["drvCfg"] and "Usb" not in ctx["exclude"]:
    ctx["gen"].update({"usbd/usbd_conf.c": "usbd/usbd_conf.c", "usbd/usbd_conf.h": "usbd/usbd_conf.h", "usbd/usbd_desc.c": "usbd/usbd_desc.c", "usbd/usbd_desc.h": "usbd/usbd_desc.h"})

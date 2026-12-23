def procedures(device, transport):
  if transport == "usbxch":
    # The stream test exercises the existing control link in place.
    yield "usb", "USB-STREAM", {}

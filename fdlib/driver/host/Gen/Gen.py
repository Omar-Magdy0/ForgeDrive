from host.Gen import Adc, Gpio, Uart, Usbxch

FIELDS = {**Gpio.FIELDS, **Uart.FIELDS, **Adc.FIELDS}


def Setup(ctx):
  ctx["gen"]["SilTick.h"] = None
  Uart.Setup(ctx)
  Usbxch.Setup(ctx)

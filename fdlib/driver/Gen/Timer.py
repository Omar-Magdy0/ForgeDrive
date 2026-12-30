from Field import Field


FIELDS = {
  "Timer.instances": Field(list, "Timer instances"),
  "Timer.instances.name": Field(str, "API identifier"),
  "Timer.instances.prescaler": Field(int, "Clock divisor minus one", 0, 65535, 0),
  "Timer.instances.channels": Field(list, "Active channels only", default=[]),
  "Timer.instances.channels.channel": Field(int, "One-based channel", 1, 4),
  "Timer.instances.channels.mode": Field(str, "pwm, compare or capture"),
  "Timer.instances.channels.inverted": Field(bool, "Active low or falling edge", default=False),
  "Timer.instances.channels.filter": Field(int, "Capture filter code", 0, 15, 0),
  "Timer.instances.channels.divider": Field(int, "Capture edge divisor (1, 2, 4, 8)", 1, 8, 1),
  "Timer.instances.channels.gpio": Field(dict, "STM32 PWM or capture pin map", default={}),
  "Timer.instances.channels.event": Field(bool, "Initially deliver channel events", default=False),
  "Timer.instances.update": Field(bool, "Initially deliver update events", default=True),
}

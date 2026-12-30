from Field import Field


FIELDS = {
  "Gpio.instances": Field(list, "Digital pins"),
  "Gpio.instances.name": Field(str, "API identifier"),
  "Gpio.instances.initial": Field(bool, "Initial output or Host input level", default=False),
  "Gpio.instances.trigger": Field(str, "none, rising, falling or both", default="none"),
}

from Field import Field


FIELDS = {
  "Adc.instances": Field(list, "ADC instances"),
  "Adc.instances.name": Field(str, "API identifier"),
  "Adc.instances.adc": Field(int, "Converter number", 1, 3),
  "Adc.instances.channels": Field(list, "Ordered external channel numbers"),
}

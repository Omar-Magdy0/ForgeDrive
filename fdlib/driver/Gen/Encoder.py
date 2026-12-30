from Field import Field


FIELDS = {
  "Encoder.instances": Field(list, "Quadrature encoders"),
  "Encoder.instances.name": Field(str, "API identifier"),
  "Encoder.instances.index": Field(bool, "Enable index input", default=False),
}

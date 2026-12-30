from Field import Field


FIELDS = {
  "Hall.instances": Field(list, "Digital Hall sensors"),
  "Hall.instances.filterNs": Field(int, "Nominal qualification time in ns, zero disables", 0, 1000000, 0),
  "Hall.instances.name": Field(str, "API identifier"),
}

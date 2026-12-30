from Field import Field


FIELDS = {
  "AdcCommon.source": Field(str, "auto, vrefint, fixed, vrefPlus or channel", default="auto"),
  "AdcCommon.referenceMv": Field(int, "Known voltage in mV or zero for automatic", 0, 3600, 0),
  "AdcCommon.adc": Field(int, "Reference converter for channel mode", 0, 3, 0),
  "AdcCommon.channel": Field(int, "External reference channel", -1, 15, -1),
}

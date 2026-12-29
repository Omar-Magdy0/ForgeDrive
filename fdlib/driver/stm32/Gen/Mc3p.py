from Config import Field

FIELDS = {
  "Mc3p.currentSensing.calSplLog2": Field(int, "Base-2 log of calibration sample count", 0, 20, 10),
  "Mc3p.instances.irq": Field(dict, "Priority map with bg, tim and sync"),
}


def PreparePwm(pwm, label):
  phases = {}
  for phase in "uvw":
    for side in "hl":
      signal = phase + side
      pair = pwm.get(signal)
      if not isinstance(pair, (list, tuple)) or len(pair) != 2:
        raise ValueError(f"{label}: pwm.{signal} requires active level and channel")
    high, channel = pwm[phase + "h"]
    low, complement = pwm[phase + "l"]
    if type(channel) is not int or channel not in (1, 2, 3) or channel in phases:
      raise ValueError(f"{label}: high-side PWM channels must be a permutation of 1, 2, 3.")
    if type(complement) is not int or complement != -channel:
      raise ValueError(f"{label}: pwm.{phase}l must use complementary channel {-channel}.")
    phases[channel] = {"phase": phase, "channel": channel, "high": high, "low": low,
                       "ccmr": 2 if channel == 3 else 1}
  return [phases[channel] for channel in (1, 2, 3)]


# Numeric ADC1 channel and sampling literals exposed by each supported LL backend.
ADC_CAPABILITIES = {"f4": (range(19), (3, 15, 28, 56, 84, 112, 144, 480))}


def PrepareAcquisition(analog, family, label):
  if family not in ADC_CAPABILITIES:
    raise ValueError(f"{label}: unsupported STM32 {family} ADC acquisition.")
  channels, samplingTimes = ADC_CAPABILITIES[family]
  injected = {}
  background = []
  currents = []
  for group in ("bg", "inj"):
    for signal, pair in analog[group].items():
      if not isinstance(pair, (list, tuple)) or len(pair) != 2:
        raise ValueError(f"{label}: {signal} requires channel and sampling cycles")
      channel, cycles = pair
      if type(channel) is not int or channel not in channels:
        raise ValueError(f"{label}: analog.{group}.{signal} unsupported ADC channel {channel!r}")
      if type(cycles) is not int or cycles not in samplingTimes:
        raise ValueError(f"{label}: analog.{group}.{signal} unsupported sampling cycles {cycles!r}")
      entry = {"channel": channel, "cycles": cycles}
      if group == "bg":
        entry["rank"] = len(background) + 1
        background.append(entry)
      else:
        injected[signal] = entry
        if signal.startswith("cs"):
          rank = len(currents) + 1
          phase = signal[-1].upper()
          entry.update(phase=phase, scale="Cs" + phase, calibrationRank=rank, svmRank=rank + 1,
                       calibrationIndex=rank - 1, svmIndex=rank)
          currents.append(entry)
  # Only the reconstruction expression uses phase order. ADC ranks follow insertion order.
  measured = [phase for phase in "UVW" if "cs" + phase.lower() in injected]
  missing = next((phase for phase in "UVW" if phase not in measured), None)
  sequence = "DISABLE" if len(background) == 1 else f"ENABLE_{len(background)}RANKS"
  return {"backgroundSequence": sequence, "background": background, "injected": injected, "currents": currents,
          "measured": measured, "missing": missing,
          "backgroundRanks": len(background), "calibrationRanks": len(currents), "svmRanks": len(currents) + 1}


def ValidateMc3p(inst, cfg, device):
  label = f"MC3P {inst['name']}"
  sensing = cfg["currentSensing"]
  topology = sensing["topology"]
  if topology not in ("twoInline", "twoShunt", "threeShunt"):
    raise ValueError(f"{label}: unsupported STM32 topology {topology!r}. Use twoInline, twoShunt or threeShunt.")
  if type(inst["pwm"].get("tim")) is not int or inst["pwm"]["tim"] != 1:
    raise ValueError(f"{label}: injected acquisition requires TIM1 TRGO.")
  if type(inst["analog"].get("adc")) is not int or inst["analog"]["adc"] != 1:
    raise ValueError(f"{label}: reference calibration requires ADC1.")
  if cfg["adcRes"] != 12:
    raise ValueError(f"{label}: acquisition requires 12-bit ADC resolution.")
  inst["pwmChannels"] = PreparePwm(inst["pwm"], label)
  # Initialization and duty writes retain the original U, V, W order.
  inst["pwmByPhase"] = sorted(inst["pwmChannels"], key=lambda output: output["phase"])
  inj = inst["analog"]["inj"]
  required = {"vsbus", "vsu", "vsv", "vsw"}
  currents = set(inj) - required
  if not required <= set(inj) or not currents <= {"csu", "csv", "csw"} or len(currents) != (3 if topology == "threeShunt" else 2):
    raise ValueError(f"{label}: expected vsbus, vsu, vsv, vsw and the phase currents required by {topology}.")
  bg = inst["analog"].get("bg", {})
  if not isinstance(bg, dict) or not 1 <= len(bg) <= 8:
    raise ValueError(f"{label}: analog.bg must contain 1 to 8 background channels for bgData.")
  inst["acquisition"] = PrepareAcquisition(inst["analog"], device["family"], label)
  if inst.get("dma", {}).get("bg", [None])[0] not in ("DMA2_STREAM0_CH0", "DMA2_STREAM4_CH0"):
    raise ValueError(f"{label}: ADC1 background DMA requires DMA2_STREAM0_CH0 or DMA2_STREAM4_CH0.")

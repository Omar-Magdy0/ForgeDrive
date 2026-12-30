"""FDGEN integration checks using the same entry point as the firmware build."""

import itertools
import json
import subprocess
import tempfile
import unittest
from pathlib import Path

from Project import PythonExe, Root


class FdgenTests(unittest.TestCase):
  def setUp(self):
    temp = tempfile.TemporaryDirectory()
    self.addCleanup(temp.cleanup)
    self.root = Path(temp.name)
    self.out = self.root / "drivers"

  def FirmwareDrivers(self):
    # Isolate the common drivers for tests that modify individual settings.
    return (Root / "ForgeDriveMC/FdDrvCfg.py").read_text() + """
firmwareConfig["nonHost"]["position"] = "OpenLoop"
drvCfg = drvCfg({"device": {"platform": "stm32"}, "configExports": {}})
"""

  def Generate(self, cfg, dev="stm32f401xc"):
    with tempfile.NamedTemporaryFile(mode="w", suffix=".py", dir=self.root, delete=False, encoding="utf-8") as source:
      source.write(cfg)
      path = Path(source.name)
    subprocess.run([PythonExe, Root / "fdlib/driver/Gen/Gen.py", path, "-d", dev, "-o", self.out], check=True)
    return json.loads((self.out / ".fd_manifest").read_text())

  def testInvalidConfigurationPreservesOutput(self):
    self.Generate("drvCfg = {}", "host")
    original = (self.out / ".fd_manifest").read_bytes()
    for cfg, device, error in (
      ("drvCfg = {'Timer': {'instances': [{'name': 'A', 'tim': 2, 'irq': {'tim': 'bad'}}]}}", "stm32f401xc", "irq.tim"),
      ("drvCfg = {'Timer': {'instances': [{'name': 'A', 'tim': 10, 'irq': {'tim': 2}, 'channels': [{'channel': 2, 'mode': 'compare'}]}]}}", "stm32f401xc", "Unsupported TIM10 channel"),
      ("drvCfg = {'Timer': {'instances': [{'name': 'A', 'channels': [{'channel': 1, 'mode': 'capture', 'divider': 3}]}]}}", "host", "capture settings"),
      ("drvCfg = {}", "unknown", "Platform not supported"),
      ("drvCfg = {}", "stm32invalid", "Unsupported STM32 device"),
      ("drvCfg = {'Adc': {'instances': [{'name': 'Aux', 'adc': 2, 'channels': [0]}]}}", "stm32f401xc", "Unsupported ADC2"),
      ("drvCfg = {'Adc': {'instances': [{'name': 'Aux', 'adc': 1, 'channels': [0, 0]}]}}", "host", "distinct external ADC"),
      ("drvCfg = {'Adc': {'instances': [{'name': 'A', 'adc': 1, 'channels': [0]}, {'name': 'B', 'adc': 1, 'channels': [1]}]}}", "host", "ADC1"),
      (self.FirmwareDrivers() + '\ndrvCfg["Adc"] = {"instances": [{"name": "Aux", "adc": 1, "channels": [0]}]}', "stm32f401xc", "ADC1"),
      ("drvCfg = {'Timer': []}", "host", "dictionary"),
      ("drvCfg = {'Timer': {'instances': [{'name': 'bad-name'}]}}", "host", "C identifier"),
      ("drvCfg = {'Timer': {'instances': [{'name': 'A'}, {'name': 'A'}]}}", "host", "Duplicate"),
      ("drvCfg = {'Timer': {'instances': [{'name': 'A'}]}}", "stm32f401xc", "tim requires int"),
      ("drvCfg = {'Usbxch': {'instances': [{'name': 'A', 'txBufSz': 0}]}}", "host", "txBufSz"),
      ("drvCfg = {}; buildCfg = {'exclude': ['Timer']}", "host", "Unknown driver"),
      ("drvCfg = {}; hooks = {'bad': None}", "host", "Invalid hook"),
    ):
      path = self.root / "Cfg.py"
      path.write_text(cfg)
      result = subprocess.run([PythonExe, Root / "fdlib/driver/Gen/Gen.py", path, "-d", device, "-o", self.out],
                              capture_output=True, text=True)
      self.assertNotEqual(result.returncode, 0)
      self.assertIn(error, result.stderr)
      self.assertEqual((self.out / ".fd_manifest").read_bytes(), original)

  def testGpioConfiguration(self):
    cfg = """
from runpy import run_path
defaults = run_path("Dvp/platform/stm32/FdDrvCfg.py")["drvCfg"]
drvCfg = {"Gpio": defaults["Gpio"]}
pin = drvCfg["Gpio"]["instances"][0]
drive = drvCfg["Gpio"]["instances"][3]
pin["irq"]["gpio"] = 1
drive["gpio"]["pin"] = ("B", 8, "OUT_OD", "PU", "medium")
"""
    device = self.Generate(cfg)["device"]
    self.assertEqual(device["irqEn"]["EXTI9_5"], 1)
    self.assertEqual(device["irqBind"]["EXTI9_5"], ["FdGpio_Dut_Irq", "FdGpio_Rise_Irq", "FdGpio_Fall_Irq"])
    system = (self.out / "System.c").read_text()
    output = system[system.index("// GPIO B8"):]
    self.assertIn("LL_GPIO_OUTPUT_OPENDRAIN", output)
    self.assertIn("LL_GPIO_PULL_UP", output)
    self.assertIn("LL_GPIO_SPEED_FREQ_MEDIUM", output)
    self.assertLess(output.index("GPIOB->BSRR = LL_GPIO_PIN_8;"), output.index("LL_GPIO_Init(GPIOB"))
    self.Generate(cfg + 'drive["initial"] = False')
    self.assertIn("GPIOB->BSRR = LL_GPIO_PIN_8 << 16;", (self.out / "System.c").read_text())
    for number, (change, error) in enumerate((
      ('pin["gpio"]["pin"] = ("A", 6, "IN", None, "low")', "EXTI line 6"),
      ('pin["gpio"]["pin"] = ("B", 6, "IN", None, "low")', "sharing GPIO"),
      ('pin["gpio"]["pin"] = ("C", 0, "IN", None, "low")', "Unavailable GPIO"),
      ('pin["gpio"]["pin"] = ("B", 5, "IN", "bad", "low")', "Invalid Gpio"),
      ('pin["gpio"]["pin"] = ("B", 5, "IN", "PD", "high")', "output speed"),
      ('pin["irq"]["gpio"] = 16', "IRQ priority"),
      ('pin["irq"] = {}', "IRQ configuration"),
      ('pin["trigger"] = "level"', "Invalid Gpio trigger"),
      ('drive["trigger"] = "rising"', "Invalid Gpio trigger"),
      ('drive["gpio"]["pin"] = ("A", 0, "AF1_PP", None, "low")', "Unsupported Gpio mode"),
      ('drive["gpio"]["pin"] = ("C", 13, "OUT_PP", None, "high")', "low speed"),
      ('drvCfg["Hall"] = defaults["Hall"]; drvCfg["Hall"]["instances"][0]["name"] = "Rotor"', "sharing GPIO"),
      ('drvCfg["Encoder"] = defaults["Encoder"]; e = drvCfg["Encoder"]["instances"][0]; e["name"] = "Shaft"; e["gpio"]["z"] = ("A", 5, "IN", None, "low")', "EXTI line 5"),
      ('drvCfg["Adc"] = defaults["Adc"]; drvCfg["Adc"]["instances"][0]["name"] = "Analog"; drive["gpio"]["pin"] = ("A", 0, "OUT_PP", None, "low")', "sharing GPIO"),
    )):
      with self.subTest(change=change):
        path = self.root / f"Gpio{number}.py"
        path.write_text(cfg + change)
        result = subprocess.run([PythonExe, Root / "fdlib/driver/Gen/Gen.py", path, "-d", "stm32f401xc", "-o", self.out],
                                capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn(error, result.stderr)

  def testPositionInputs(self):
    cfg = (Root / "Dvp/platform/stm32/FdDrvCfg.py").read_text() + """
drvCfg["Encoder"]["instances"][0]["name"] = "Shaft"
drvCfg["Encoder"]["instances"][0]["gpio"]["z"] = ("B", 8, "IN", None, "low")
drvCfg["Encoder"]["instances"][0]["irq"]["index"] = 1
drvCfg["Hall"]["instances"][0]["name"] = "Rotor"
drvCfg = {key: drvCfg[key] for key in ("Hall", "Encoder")}
"""
    manifest = self.Generate(cfg)
    self.assertEqual(manifest["error"], [])
    device = manifest["device"]
    self.assertFalse((self.out / "Gpio.h").exists())
    self.assertNotIn("FdGpio", (self.out / "Hall.c").read_text() + (self.out / "Encoder.c").read_text())
    self.assertEqual(device["irqBind"]["EXTI9_5"], ["FdEncoder_Shaft_Irq"])
    self.assertEqual(device["irqEn"]["EXTI9_5"], 1)
    self.assertIn("TIM2", device["clkEn"])
    self.assertEqual(set(device["gpio"]), {"A0", "A1", "B4", "B5", "B0", "B8"})
    self.assertEqual(device["irqBind"]["TIM3"], ["FdHall_Rotor_Irq"])
    self.assertNotIn("EXTI", (self.out / "Hall.c").read_text())
    self.assertIn("TIM_CR2_TI1S", (self.out / "Hall.c").read_text())
    self.Generate(cfg + 'drvCfg["Hall"]["instances"][0]["filterNs"] = 1524')
    self.assertIn("(12U << 4)", (self.out / "Hall.c").read_text())
    self.assertIn("TIM_SMCR_SMS_0 | TIM_SMCR_SMS_1", (self.out / "Encoder.c").read_text())
    self.Generate(cfg + """
encoder = drvCfg["Encoder"]["instances"][0]
encoder.update(index=False, irq={}, filter=7, inverted=True)
del encoder["gpio"]["z"]
""")
    source = (self.out / "Encoder.c").read_text()
    self.assertNotIn("OnIndex", source)
    self.assertIn("TIM_CCER_CC1P", source)
    self.assertIn("7U << 12", source)
    for number, (change, error) in enumerate((
      ('encoder["tim"] = 9', "outside allowed range"),
      ('encoder["filter"] = 16', "outside allowed range"),
      ('encoder["gpio"]["a"] = ("A", 2, "AF1_PP", None, "low")', "channel a"),
      ('encoder["gpio"]["b"] = ("A", 1, "AF2_PP", None, "low")', "channel b"),
      ('encoder["tim"] = 3', "already allocated"),
      ('hall["tim"] = 9', "outside allowed range"),
      ('hall["gpio"]["a"] = ("B", 4, "AF1_PP", None, "low")', "channel 1"),
      ('hall["gpio"]["b"] = ("A", 6, "AF2_PP", None, "low")', "channel 2"),
      ('hall["filterNs"] = 1000', "Unsupported Hall filterNs"),
      ('hall["filterNs"] = -1', "outside allowed range"),
      ('encoder["gpio"]["z"] = ("B", 5, "IN", None, "low")', "sharing GPIO"),
      ('encoder["index"] = False', "requires GPIO"),
      ('encoder["irq"]["index"] = 16', "IRQ priority"),
      ('hall["gpio"]["a"] = ("C", 0, "IN", None, "low")', "Unavailable GPIO"),
      ('drvCfg["Timer"] = {"instances": [dict(name="Clock",tim=2,irq={"tim":2})]}', "already allocated"),
      ('hall["extra"] = 1', "Unsupported Hall"),
    )):
      with self.subTest(change=change):
        path = self.root / f"Position{number}.py"
        path.write_text(cfg + 'encoder = drvCfg["Encoder"]["instances"][0]\nhall = drvCfg["Hall"]["instances"][0]\n' + change)
        result = subprocess.run([PythonExe, Root / "fdlib/driver/Gen/Gen.py", path, "-d", "stm32f401xc", "-o", self.out],
                                capture_output=True, text=True)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn(error, result.stderr)

  def testDeterministicGeneration(self):
    for device in ("host", "stm32f401xc"):
      cfg = (Root / "ForgeDriveMC/FdDrvCfg.py").read_text()
      self.Generate(cfg, device)
      files = {p: p.read_bytes() for p in self.out.rglob("*") if p.is_file()}
      self.Generate(cfg, device)
      self.assertEqual(files, {p: p.read_bytes() for p in self.out.rglob("*") if p.is_file()})

  def testHooksAndModuleInput(self):
    cfg = self.root / "ConfigInput.py"
    cfg.write_text("""
drvCfg = {}
def Record(stage):
  return lambda ctx: ctx["warning"].append(stage)
hooks = {stage: Record(stage) for stage in ("preSetup", "postSetup", "postRender", "postDirectives")}
""")
    subprocess.run([PythonExe, "-c", """
from Gen import Generate
from pathlib import Path
Generate("ConfigInput", "host", Path("first"))
Generate("ConfigInput", "host", Path("second"))
"""], cwd=self.root, env={"PYTHONPATH": str(Root / "fdlib/driver/Gen")}, check=True)
    for output in ("first", "second"):
      manifest = json.loads((self.root / output / ".fd_manifest").read_text())
      self.assertEqual(manifest["warning"], ["preSetup", "postSetup", "postRender", "postDirectives"])

  def testConfigurationReference(self):
    tables = subprocess.check_output([PythonExe, Root / "fdlib/driver/Gen/Config.py"], text=True)
    guide = (Root / "docs/fdlib/driver/index.md").read_text()
    self.assertIn(tables, guide)

  def testCalibrationDefault(self):
    cfg = self.FirmwareDrivers()
    self.Generate(cfg)
    source = (self.out / "Mc3p.c").read_bytes()
    self.Generate(cfg + '\ndel drvCfg["Mc3p"]["currentSensing"]["calSplLog2"]')
    self.assertEqual(source, (self.out / "Mc3p.c").read_bytes())

  def testCycleCounterCapability(self):
    self.assertEqual(self.Generate("drvCfg = {}")["error"], [])
    cmsis = Root / "thirdparty/CMSIS"
    flags = ["-mthumb", "-I", self.out, "-I", Root / "fdlib/fd", "-I", cmsis / "Core/Include",
             "-I", cmsis / "Device/ST/STM32F4xx/Include"]
    header = self.out / "Drv.h"
    original = header.read_text()
    for core, device, expected in (("cortex-m4", "stm32f401xc.h", 1), ("cortex-m0plus", "core_cm0plus.h", 0)):
      # The checkout has no M0+ board package. Substitute only the generated core ID.
      header.write_text(original.replace("#define FDDRV_DEVICE_CPUCORE_CORTEX_M4",
                                         "#define FDDRV_DEVICE_CPUCORE_" + core.upper().replace("-", "_")))
      for order in (("Drv.h", device), (device, "Drv.h")):
        source = "typedef int IRQn_Type;\n#define __NVIC_PRIO_BITS 2\n" if expected == 0 else ""
        source += "".join(f'#include "{name}"\n' for name in order)
        source += f"static_assert(FDDRV_CCNT_AVAILABLE == {expected});\n"
        subprocess.run(["arm-none-eabi-g++", *flags, f"-mcpu={core}", "-std=c++17", "-x", "c++",
                        "-c", "-", "-o", self.root / "caller.o"], input=source, text=True, check=True)
    # Cross-compile the actual unavailable implementation without F4 peripheral definitions.
    driver = (self.out / "Drv.c").read_text()
    counter = driver[driver.index("void  FdDrv_CCntInit"):driver.index("FdDrvAtomicState FdDrv_AtomicStart")]
    subprocess.run(["arm-none-eabi-gcc", *flags, "-mcpu=cortex-m0plus", "-x", "c", "-c", "-",
                    "-o", self.root / "counter.o"], input=source.split("static_assert")[0] + counter, text=True, check=True)
    self.assertEqual(self.Generate("drvCfg = {}", "host")["error"], [])
    subprocess.run(["cc", "-I", self.out, "-I", Root / "fdlib/fd", "-x", "c", "-fsyntax-only", "-"],
                   input='#include "Drv.h"\n_Static_assert(!FDDRV_CCNT_AVAILABLE, "host");\n', text=True, check=True)

  def testStm32UsbReceive(self):
    cfg = (Root / "Dvp/platform/stm32/FdDrvCfg.py").read_text() + "\ndrvCfg = IoPort"
    self.assertEqual(self.Generate(cfg)["error"], [])
    # Keep the real USB core declarations, class and generated driver. Replace only board dependencies.
    (self.out / "System.h").write_text("void Error_Handler(void);\n")
    (self.out / "DrvAtomic.h").write_bytes((Root / "fdlib/driver/DrvAtomic.h").read_bytes())
    (self.out / "usbd_conf.h").write_text("""
#include <stdint.h>
#include <string.h>
#define __weak __attribute__((weak))
#define __PACKED __attribute__((packed))
#define __IO volatile
#define __STATIC_INLINE static inline
#define USBD_SUPPORT_USER_STRING_DESC 1
#define DEVICE_FS 0
typedef int PCD_HandleTypeDef;
""")
    usb = Root / "thirdparty/stm32/usbd"
    exe = self.root / "usb_rx"
    subprocess.run(["cc", "-std=c11", "-I", self.out, "-I", Root / "fdlib/fd",
                    "-I", usb / "Core/Inc", "-I", usb / "Class/XCH/Inc",
                    "-I", self.out / "usbd", self.out / "Usbxch.c", usb / "Class/XCH/Src/usbd_xch.c",
                    Root / "fdlib/test/driver/usbxch/test_stm32_rx.c", "-o", exe], check=True)
    subprocess.run([exe], check=True)

  def Reject(self, cfg, diagnostic, dev="stm32f401xc"):
    with tempfile.NamedTemporaryFile(mode="w", suffix=".py", dir=self.root, delete=False) as source:
      source.write(cfg)
      path = Path(source.name)
    result = subprocess.run([PythonExe, Root / "fdlib/driver/Gen/Gen.py", path, "-d", dev, "-o", self.out],
                            capture_output=True, text=True)
    self.assertNotEqual(result.returncode, 0)
    self.assertIn(diagnostic, result.stderr)
    self.assertFalse((self.out / "temp").exists())

  def testStm32PwmMappings(self):
    cfg = self.FirmwareDrivers() + '\npwm = drvCfg["Mc3p"]["instances"][0]["pwm"]\n'
    for change, diagnostic in (
      ('pwm.update(uh=(1, 1), ul=(1, -1))', "permutation"),
      ('del pwm["wh"]', "pwm.wh"),
      ('del pwm["ul"]', "pwm.ul"),
      ('pwm["uh"] = (1, 4)', "permutation"),
      ('pwm["uh"] = (1, 0)', "permutation"),
      ('pwm["uh"] = (1, "3")', "permutation"),
      ('pwm["ul"] = (1, -1)', "complementary channel -3"),
      ('pwm["wl"] = (1, 2)', "complementary channel -2"),
    ):
      self.Reject(cfg + change, diagnostic)

    cmsis = Root / "thirdparty/CMSIS"
    for channels in itertools.permutations((1, 2, 3)):
      variant = cfg + f'for phase, channel in zip("uvw", {channels}):\n'
      variant += '  pwm[phase + "h"] = (1, channel)\n  pwm[phase + "l"] = (1, -channel)\n'
      self.assertEqual(self.Generate(variant)["error"], [])
      source = (self.out / "Mc3p.c").read_text()
      for phase, channel in zip("uvw", channels):
        self.assertIn(f"LL_TIM_OC_Init(tim, LL_TIM_CHANNEL_CH{channel}, &{phase}_tim_OCInit)", source)
        self.assertIn(f"tim->CCR{channel} = compare{phase.upper()};", source)
      self.assertEqual(source.count("switch (state_"), 3)
      # Execute the emitted register operations against a local CMSIS timer image.
      masks = source[source.index("#define CC1E_MASK"):source.index("typedef struct")]
      state = source[source.index("void FdMc3p_MC3P1_WritePhaseState"):source.index("void FdMc3p_MC3P1_WritePhaseDuty")]
      test = """
#include <assert.h>
#include "Mc3p.h"
#define STM32F401xC
#include "stm32f4xx_ll_tim.h"
#undef TIM1
static TIM_TypeDef timer;
#define TIM1 (&timer)
""" + masks + state + """
int main(void) {
  FdMc3pHandle handle = {0};
  const unsigned channels[] = {CHANNELS};
  const unsigned modes[] = {4, 6, 6, 6, 5, 4};
  const unsigned enables[] = {4, 1, 4, 5, 5, 5};
  for (unsigned u = 0; u < 6; ++u)
    for (unsigned v = 0; v < 6; ++v)
      for (unsigned w = 0; w < 6; ++w) {
        const unsigned states[] = {u, v, w};
        timer.CCER = 0xAAAA;
        timer.CCMR1 = timer.CCMR2 = 0xFFFF;
        timer.EGR = 1;
        FdMc3p_MC3P1_WritePhaseState(&handle, u, v, w);
        unsigned ccer = 0xAAAA, ccmr1 = 0x8F8F, ccmr2 = 0xFF8F;
        for (unsigned i = 0; i < 3; ++i) {
          unsigned channel = channels[i], state = states[i];
          ccer |= enables[state] << (4 * (channel - 1));
          if (channel == 3) ccmr2 |= modes[state] << 4;
          else ccmr1 |= modes[state] << (channel == 1 ? 4 : 12);
        }
        assert(timer.CCER == ccer && timer.CCMR1 == ccmr1 && timer.CCMR2 == ccmr2);
        assert(timer.EGR == (1 | TIM_EGR_COMG));
      }
}
""".replace("CHANNELS", ", ".join(map(str, channels)))
      exe = self.root / "pwm"
      subprocess.run(["cc", "-std=gnu11", "-I", self.out, "-I", Root / "fdlib/fd", "-I", cmsis / "Core/Include",
                      "-I", cmsis / "Device/ST/STM32F4xx/Include",
                      "-I", Root / "thirdparty/stm32/f4/STM32F4xx_HAL_Driver/Inc", "-x", "c", "-", "-o", exe],
                     input=test, text=True, check=True)
      subprocess.run([exe], check=True)

  def testStm32AcquisitionOrder(self):
    cfg = self.FirmwareDrivers() + """
analog = drvCfg["Mc3p"]["instances"][0]["analog"]
analog["inj"] = dict(reversed(list(analog["inj"].items())))
analog["bg"] = {"first": (18, 480), "second": (0, 3)}
"""
    self.assertEqual(self.Generate(cfg)["error"], [])
    source = (self.out / "Mc3p.c").read_text()
    for rank, channel in enumerate((18, 0), 1):
      self.assertIn(f"LL_ADC_REG_RANK_{rank}, LL_ADC_CHANNEL_{channel}", source)
    self.assertIn("LL_ADC_CHANNEL_18, LL_ADC_SAMPLINGTIME_480CYCLES", source)
    self.assertIn("LL_ADC_CHANNEL_0, LL_ADC_SAMPLINGTIME_3CYCLES", source)
    for index, (phase, channel) in enumerate((("U", 5), ("W", 4))):
      self.assertIn(f"LL_ADC_INJ_RANK_{index + 1}, LL_ADC_CHANNEL_{channel}", source)
      self.assertIn(f"LL_ADC_INJ_RANK_{index + 2}, LL_ADC_CHANNEL_{channel}", source)
      self.assertIn(f"COPY_SCALE({index + 1}, FdMc3pSync_Cs{phase})", source)
      self.assertIn(f"FdMc3pSync_Cs{phase}][1] = (calibration_sum[{index}]", source)
      read = source.split(f"svm->c{phase}_Q15 =", 1)[1].split(";", 1)[0]
      self.assertIn(f"rankScale[{index + 1}]", read)
      self.assertIn(f"LL_ADC_INJ_RANK_{index + 2}", read)
    self.assertIn("svm->cV_Q15 =", source)
    for value, diagnostic in (("(-1, 15)", "ADC channel"), ("(19, 15)", "ADC channel"),
                              ("(0, 0)", "sampling cycles"), ("(1, 55)", "sampling cycles"),
                              ("(1, None)", "sampling cycles"), ("(True, 15)", "ADC channel")):
      self.Reject(cfg + f'analog["inj"]["csu"] = {value}', diagnostic)
    self.Reject(cfg + 'analog["bg"]["first"] = (0, 100)', "sampling cycles")

  def testUsbxchCapacities(self):
    for device, tx, rx in (("host", 1, 2), ("host", 65536, 65535),
                           ("stm32f401xc", 2, 65), ("stm32f401xc", 65535, 65535)):
      cfg = f'drvCfg = {{"Usbxch": {{"instances": [dict(name="Link", txBufSz={tx}, rxBufSz={rx})]}}}}'
      self.assertEqual(self.Generate(cfg, device)["error"], [])
    for device, tx, rx, field in (
      ("host", 1, 1, "rxBufSz"), ("host", 1, 65536, "rxBufSz"),
      ("stm32f401xc", 1, 65, "txBufSz"), ("stm32f401xc", 65536, 65, "txBufSz"),
      ("stm32f401xc", 2, 64, "rxBufSz"), ("stm32f401xc", 2, 65536, "rxBufSz"),
    ):
      cfg = f'drvCfg = {{"Usbxch": {{"instances": [dict(name="Link", txBufSz={tx}, rxBufSz={rx})]}}}}'
      self.Reject(cfg, field, device)

  def testStm32Mc3pAcquisition(self):
    cfg = self.FirmwareDrivers() + """
mc = drvCfg["Mc3p"]
inst = mc["instances"][0]
analog = inst["analog"]
"""
    for topology, count in (("twoInline", 2), ("twoShunt", 2), ("threeShunt", 3)):
      variant = cfg + f'mc["currentSensing"]["topology"] = "{topology}"\n'
      if count == 3:
        variant += 'analog["inj"]["csv"] = (8, 15)\n'
      self.assertEqual(self.Generate(variant)["error"], [])
      source = (self.out / "Mc3p.c").read_text()
      self.assertIn("destination = (uint32_t)(uintptr_t)&h->bgData[0]", source)
      self.assertIn("LL_DMA_SetDataLength(bg_dma, bg_stream, 2)", source)
      self.assertLess(source.index("LL_DMA_GetMemoryAddress"), source.index("LL_DMA_EnableStream"))
      self.assertIn("LL_ADC_REG_RANK_1, LL_ADC_CHANNEL_6", source)
      self.assertIn("LL_ADC_REG_RANK_2, LL_ADC_CHANNEL_7", source)
      self.assertIn("LL_ADC_INJ_TRIG_EXT_TIM1_TRGO", source)
      self.assertIn("LL_TIM_TRGO_OC4REF", source)
      manager = (self.out / "AdcCommon.c").read_text()
      self.assertIn("LL_ADC_CLOCK_SYNC_PCLK_DIV4", manager)
      self.assertNotIn("LL_ADC_CommonInit(", source)
      self.assertFalse((self.out / "Adc.c").exists())
      self.assertIn("LL_ADC_INJ_RANK_1, LL_ADC_CHANNEL_0", source)
      self.assertIn("LL_ADC_INJ_RANK_2, LL_ADC_CHANNEL_4", source)
      self.assertIn("LL_ADC_INJ_RANK_3, LL_ADC_CHANNEL_5", source)
      self.assertIn(f".SequencerLength  = LL_ADC_INJ_SEQ_SCAN_ENABLE_{count + 1}RANKS", source)
      self.assertIn(f"LL_ADC_INJ_SetSequencerLength(adc, LL_ADC_INJ_SEQ_SCAN_ENABLE_{count}RANKS)", source)
      self.assertIn("LL_ADC_INJ_SetSequencerLength(adc, LL_ADC_INJ_SEQ_SCAN_ENABLE_3RANKS)", source)
      self.assertIn("LL_ADC_INJ_RANK_2, trapVs_map->channel", source)
      self.assertIn("LL_ADC_INJ_RANK_3, trapCs_map->channel", source)
      self.assertIn("COPY_SCALE(1, trapVs_map->scale_idx)", source)
      self.assertIn("COPY_SCALE_SIGNED(2, trapCs_map->scale_idx, trapCs_map->sign)", source)
      self.assertLess(source.index("if (h->config.offsetCalib)"), source.index("MC3P1_ConfigureSvmScan(h)"))
      self.assertLess(source.index("MC3P1_ConfigureSvmScan(h)"), source.index("LL_TIM_EnableCounter"))
      self.assertLess(source.index("LL_ADC_INJ_Init(adc"), source.index("LL_ADC_Enable(adc)", source.index("LL_ADC_INJ_Init(adc")))
      self.assertIn("LL_ADC_ClearFlag_JEOS(adc);\n    LL_ADC_INJ_StartConversionSWStart", source)
      voltage = [(3, "VsW", 1), (2, "VsV", 1), (1, "VsU", 1)] * 2
      current = [(5, "CsU", 1), (4, "CsW", -1), (4, "CsW", -1),
                 (5, "CsU", -1), (5, "CsU", -1), (4, "CsW", 1)]
      if count == 3:
        current[0] = current[5] = (8, "CsV", -1)
        self.assertIn("LL_ADC_INJ_RANK_4, LL_ADC_CHANNEL_8", source)
      for table, expected in (("trapVsTable", voltage), ("trapCsTable", current)):
        entries = source.split(table + "[6] =", 1)[1].split("};", 1)[0]
        self.assertEqual("".join(entries.split()), "{" + "".join(
          f"{{LL_ADC_CHANNEL_{channel},FdMc3pSync_{scale},{sign}}}," for channel, scale, sign in expected))

    for count in (1, 8):
      self.Generate(cfg + f'analog["bg"] = {{str(i): (i, 56) for i in range({count})}}')
      source = (self.out / "Mc3p.c").read_text()
      self.assertIn(f"LL_DMA_SetDataLength(bg_dma, bg_stream, {count})", source, [line for line in source.splitlines() if "SetDataLength" in line])
      self.assertIn("LL_ADC_REG_SEQ_SCAN_DISABLE" if count == 1 else "LL_ADC_REG_SEQ_SCAN_ENABLE_8RANKS", source)

  def testStm32Mc3pDiagnostics(self):
    cfg = self.FirmwareDrivers() + '\nmc = drvCfg["Mc3p"]\ninst = mc["instances"][0]\n'
    for change, diagnostic in (
      ('inst["analog"]["bg"] = {}', "1 to 8 background channels"),
      ('inst["analog"]["bg"] = dict.fromkeys(range(9), (6, 56))', "1 to 8 background channels"),
      ('inst["pwm"]["tim"] = 2', "TIM1 TRGO"),
      ('inst["dma"]["bg"] = ("DMA1_STREAM0_CH1", "medium")', "ADC1 background DMA"),
      ('mc["currentSensing"]["topology"] = "singleShunt"', "unsupported STM32 topology"),
      ('mc["currentSensing"]["topology"] = "inline"', "unsupported STM32 topology"),
      ('mc["currentSensing"]["topology"] = "threeShunt"', "phase currents"),
      ('del inst["analog"]["inj"]["vsu"]', "vsbus, vsu, vsv, vsw"),
    ):
      self.Reject(cfg + change, diagnostic)
      self.assertFalse((self.out / "Mc3p.c").exists())

  def testResourceSelection(self):
    cfg = self.FirmwareDrivers() + "\n"
    base = self.Generate(cfg)
    self.assertEqual(base["error"], [])
    self.assertEqual(base, self.Generate(cfg + "buildCfg = {}"))
    dev = base["device"]
    self.assertEqual(dev["irqBind"]["TIM1_UP_TIM10"], ["MC3P1_tim_up_irqhandler", "TIMERxMC_tim10_irqhandler"])
    self.assertEqual(dev["irqEn"]["TIM1_UP_TIM10"], 1)
    self.assertIn("GPIOB", dev["clkEn"])
    headers = {name: (self.out / name).read_bytes() for name in ("Timer.h", "Mc3p.h")}

    # Reuse the output tree to catch stale sources that CMake would still compile.
    selected = self.Generate(cfg + 'buildCfg = {"exclude": ["Mc3p"]}')
    self.assertEqual(selected["error"], [])
    self.assertEqual(selected["device"]["irqBind"]["TIM1_UP_TIM10"], ["TIMERxMC_tim10_irqhandler"])
    self.assertEqual(selected["device"]["irqEn"]["TIM1_UP_TIM10"], 2)

    selected = self.Generate(cfg + 'buildCfg = {"exclude": ["Mc3p", "Timer"]}')
    self.assertEqual(selected["error"], [])
    for name, data in headers.items():
      self.assertEqual((self.out / name).read_bytes(), data)
    for name in ("Mc3p.c", "Timer.c", "Adc.c"):
      self.assertFalse((self.out / name).exists())
    dev = selected["device"]
    self.assertEqual(set(dev["gpio"]), {"A11", "A12"})
    self.assertEqual(dev["dma"], {})
    self.assertEqual(dev["clkEn"], ["GPIOA", "SYSCFG", "USB_OTG_FS"])
    self.assertEqual(dev["irqBind"], {"OTG_FS": ["usbxch_handle"]})
    system = (self.out / "System.c").read_text()
    self.assertIn("__HAL_RCC_GPIOA_CLK_ENABLE();", system)
    self.assertNotIn("TIM1_UP_TIM10_IRQHandler", system)
    self.assertNotIn("stm32f4xx_ll_tim.c", (self.out / "CMakeLists.txt").read_text())

  def testAdcReferenceSources(self):
    config = 'drvCfg = {"AdcCommon": dict(source="channel", referenceMv=1200, adc=3, channel=10)}'
    device = self.Generate(config, "stm32f407vx")["device"]
    self.assertEqual(device["adc"], {})
    self.assertEqual(device["gpio"]["C0"]["cfg"], ["C", 0, "AN", None, "low"])
    self.assertIn("ADC3", device["clkEn"])
    system = (self.out / "System.c").read_text()
    self.assertIn("__HAL_RCC_GPIOC_CLK_ENABLE()", system)
    self.assertIn("LL_GPIO_MODE_ANALOG", system)
    self.assertIn("LL_GPIO_PULL_NO", system)
    manager = (self.out / "AdcCommon.c").read_text()
    self.assertIn("ADC_TypeDef* adc = ADC3", manager)
    self.assertIn("LL_ADC_CHANNEL_10", manager)
    self.assertIn("LL_ADC_SAMPLINGTIME_480CYCLES", manager)
    self.assertLess(manager.index("MeasureReference(adc)"), manager.index("LL_ADC_DeInit(adc)"))
    self.assertNotIn("VREFINT", manager)
    for channel, pin in ((4, "F6"), (9, "F3"), (14, "F4"), (15, "F5")):
      route = config.replace("channel=10", f"channel={channel}")
      self.assertIn(pin, self.Generate(route, "stm32f407zx")["device"]["gpio"])
    runtime = config + '\ndrvCfg["Adc"] = {"instances": [dict(name="Aux", adc=3, channels=[11])]}'
    device = self.Generate(runtime, "stm32f407vx")["device"]
    self.assertEqual(device["adc"], {"3": "Adc.Aux"})
    drv = (self.out / "Drv.c").read_text()
    self.assertLess(drv.index("SystemGPIO_Init();"), drv.index("FdAdcCommon_Init(h)"))
    self.assertLess(drv.index("FdAdcCommon_Init(h)"), drv.index("FdAdc_Init();"))
    dedicated = 'drvCfg = {"AdcCommon": dict(source="vrefPlus", referenceMv=2500)}'
    self.assertEqual(self.Generate(dedicated, "stm32f407vx")["device"]["gpio"], {})
    self.assertNotIn("MeasureReference", (self.out / "AdcCommon.c").read_text())
    for invalid, target in ((dedicated, "stm32f401xc"), (config, "stm32f401xc"),
                            (config.replace("adc=3", "adc=1"), "stm32f401xc"),
                            (config.replace("adc=3", "adc=1"), "stm32f401cc"),
                            (config.replace("channel=10", "channel=14"), "stm32f407vx"),
                            (runtime.replace("channels=[11]", "channels=[10]"), "stm32f407vx"),
                            (config.replace("channel=10", "channel=4"), "stm32f407vx"),
                            (config.replace("referenceMv=1200", "referenceMv=0"), "host"),
                            (config.replace("source=\"channel\"", "source=\"fixed\""), "host")):
      with self.assertRaises(subprocess.CalledProcessError):
        self.Generate(invalid, target)

  def testAdcCalibrationStartup(self):
    fixture = """
#include "AdcCommon.h"
#include <assert.h>
typedef struct { unsigned CCR; } ADC_TypeDef;
typedef struct { unsigned CommonClock; } LL_ADC_CommonInitTypeDef;
static ADC_TypeDef converter;
static unsigned enabled, released, failures, delay, reads, sample, timeout;
static uint16_t factoryCode = 1500;
#define ADC1 (&converter)
#define ADC ADC1
#define VREFINT_CAL_ADDR (&factoryCode)
#define VREFINT_CAL_VREF 3300
#define LL_ADC_DELAY_VREFINT_STAB_US 10
#define ADC_CCR_TSVREFE 1
#define LL_ADC_CHANNEL_VREFINT 17
#define LL_ADC_CHANNEL_3 3
#define LL_ADC_SAMPLINGTIME_480CYCLES 480
#define LL_ADC_REG_RANK_1 1
#define LL_ADC_CLOCK_SYNC_PCLK_DIV4 4
#define LL_ADC_CommonInit(a,b) ((void)0)
#define LL_ADC_SetChannelSamplingTime(a,b,c) ((void)0)
#define LL_ADC_REG_SetSequencerRanks(a,b,c) ((void)0)
#define LL_ADC_Enable(a) (enabled=1)
#define LL_ADC_Disable(a) (enabled=0)
#define LL_ADC_DeInit(a) (released=1)
#define LL_ADC_REG_StartConversionSWStart(a) assert(enabled && delay)
#define LL_ADC_IsActiveFlag_EOCS(a) (!timeout)
#define LL_ADC_REG_ReadConversionData12(a) (reads++ ? sample : 0)
static void SystemDelayUs(uint32_t us) { delay=us; }
static void Error_Handler(void) { assert(!enabled && released); ++failures; }
"""
    for source, voltage, count, delay in (("vrefint", 0, 30, 10), ("channel", 1200, 8, 3)):
      cfg = f'drvCfg = {{"AdcCommon": dict(source="{source}", referenceMv={voltage})}}'
      if source == "channel":
        cfg += '\ndrvCfg["AdcCommon"].update(adc=1, channel=3)'
      self.Generate(cfg)
      manager = (self.out / "AdcCommon.c").read_text()
      program = fixture + manager[manager.index("static float MeasureReference"):] + f"""
int main(void) {{
  FdDrv h = {{0}};
  sample = {1650 if source == "vrefint" else 1638};
  FdAdcCommon_Init(&h);
  assert(!failures && released && !enabled && !converter.CCR);
  assert(reads == {count + 1} && delay == {delay});
  assert(h.adcRefVlt > 2.9999f && h.adcRefVlt < 3.0001f);
  assert(h.adc2Vlt == h.adcRefVlt / 4095.0f);
  for (unsigned i=0; i<4; ++i) {{
    reads = released = 0;
    sample = i==0 ? 0 : i==1 ? 4095 : 1;
    timeout = i==3;
    FdAdcCommon_Init(&h);
    assert(failures == i+1 && !enabled && released && !converter.CCR);
    assert(!h.adcRefVlt && !h.adc2Vlt);
  }}
}}
"""
      binary = self.root / "reference"
      subprocess.run(["cc", "-std=c11", "-I", self.out, "-I", Root / "fdlib/fd", "-x", "c", "-", "-o", binary],
                     input=program, text=True, check=True)
      subprocess.run([binary], check=True, timeout=5)

  def testHostReferenceModes(self):
    for options, expected in (("", 3300), ("source='vrefint', simulatedMv=2900", 2900),
                              ("referenceMv=2500", 2500), ("source='fixed', referenceMv=2800", 2800),
                              ("source='vrefPlus', referenceMv=3000", 3000)):
      self.Generate(f'drvCfg = {{"AdcCommon": dict({options})}}', "host")
      program = f"""
#include "AdcCommon.h"
#include <cassert>
int main() {{
  FdDrv h{{}};
  FdAdcCommon_Init(&h);
  assert(h.adcRefVlt == {expected}/1000.0f);
  assert(h.adc2Vlt == h.adcRefVlt/4095.0f);
}}
"""
      binary = self.root / "reference"
      subprocess.run(["c++", "-std=c++20", "-I", self.out, "-I", Root / "fdlib/fd",
                      self.out / "AdcCommon.cpp", "-x", "c++", "-", "-o", binary],
                     input=program, text=True, check=True)
      subprocess.run([binary], check=True, timeout=5)

  def testHostAdcReference(self):
    config = """drvCfg = {"AdcCommon": dict(source="channel", referenceMv=1200, adc=1, channel=10,
                                             simulatedMv=3000),
                       "Adc": {"instances": [dict(name="A", adc=1, channels=[0]),
                                             dict(name="B", adc=2, channels=[1])]}}"""
    self.Generate(config, "host")
    self.BuildHostTimer("""
#include "AdcCommon.h"
#include "Adc.h"
#include <cassert>
#include <cmath>
int main() {
  assert(FdAdcCommon_Reference(1.2f,0)==0);
  assert(FdAdcCommon_Reference(1.2f,4095)==0);
  assert(FdAdcCommon_Reference(1.2f,10)==0);
  assert(FdAdcCommon_Reference(1.2f,4000)==0);
  FdDrv_Init(&DRV);
  assert(std::abs(DRV.adcRefVlt-3.0f)<0.00001f);
  assert(DRV.adc2Vlt==DRV.adcRefVlt/4095.0f);
  float a,b;
  assert(Fd::A::Input(0,1638) && Fd::B::Input(0,1638));
  assert(Fd::A::Trigger() && Fd::B::Trigger());
  assert(Fd::A::Wait(1) && Fd::B::Wait(1));
  assert(Fd::A::Read(0,&a) && Fd::B::Read(0,&b));
  assert(a==b && std::abs(a-1.2f)<0.00001f);
}
""")

  def testAdcOwnership(self):
    cfg = self.FirmwareDrivers() + """
drvCfg["Adc"] = {"instances": [{"name": "Aux", "adc": 3, "channels": [10, 11]}]}
drvCfg["AdcCommon"] = {"referenceMv": 2500}
"""
    device = self.Generate(cfg, "stm32f407vx")["device"]
    self.assertEqual(device["adc"], {"1": "Mc3p.MC3P1", "3": "Adc.Aux"})
    self.assertIn("ADC3", device["clkEn"])
    self.assertIn("C0", device["gpio"])
    self.assertNotIn("VREFINT", (self.out / "AdcCommon.c").read_text())
    self.assertIn("ADC3", (self.out / "Adc.c").read_text())
    self.assertNotIn("ADC1", (self.out / "Adc.c").read_text())

  def testInterfaceOnly(self):
    cfg = """
drvCfg = {
  "Mc3p": {"instances": [{"name": "Bridge"}], "vsScl": 60, "csScl": 50, "adcRes": 12},
  "Adc": {"instances": [{"name": "Aux", "adc": 1, "channels": [0]}]},
}
buildCfg = {"exclude": ["Mc3p"]}
"""
    self.assertEqual(self.Generate(cfg)["error"], [])
    self.assertIn("FdMc3p_Bridge_WriteTrap", (self.out / "Mc3p.h").read_text())
    self.assertTrue((self.out / "Adc.c").exists())
    self.assertFalse((self.out / "Mc3p.c").exists())

  def testGpioInterruptDispatch(self):
    self.Generate("""
from runpy import run_path
drvCfg = {"Gpio": run_path("Dvp/platform/stm32/FdDrvCfg.py")["drvCfg"]["Gpio"]}
""")
    source = (self.out / "Gpio.c").read_text()
    system = (self.out / "System.c").read_text()
    fixture = """
#include "Gpio.h"
#include <assert.h>
static struct { unsigned PR, IMR, RTSR, FTSR, EMR; } exti;
static struct { unsigned IDR, ODR, BSRR; } gpio;
static struct { unsigned EXTICR[4]; } config;
#define EXTI (&exti)
#define GPIOB (&gpio)
#define SYSCFG (&config)
FdDrvAtomicState FdDrv_AtomicStart(void) { return 0; }
void FdDrv_AtomicEnd(FdDrvAtomicState state) {}
static unsigned pending, calls;
static void Observe(unsigned mask) {
  assert(exti.PR == mask);
  pending &= ~mask;
  exti.PR = pending;
  calls |= mask;
}
void FdGpioInst_Event(Dut, OnChange)(void) { Observe(0x20); }
void FdGpioInst_Event(Rise, OnChange)(void) { Observe(0x40); }
void FdGpioInst_Event(Fall, OnChange)(void) { Observe(0x80); }
"""
    fixture += source[source.index("FdGpioHandle Dut;"):]
    fixture += system[system.index("void EXTI9_5_IRQHandler(void)"):]
    fixture += """
int main(void) {
  exti.RTSR = exti.FTSR = 0x1e0;
  FdGpioInst_Init(Dut);
  FdGpioInst_Init(Rise);
  FdGpioInst_Init(Fall);
  assert(exti.IMR == 0xe0 && exti.RTSR == 0x160 && exti.FTSR == 0x1a0);
  assert(config.EXTICR[1] == 0x1110);
  pending = exti.PR = 0x1e0;
  EXTI9_5_IRQHandler();
  assert(calls == 0xe0 && exti.PR == 0x100);
  calls = 0;
  EXTI9_5_IRQHandler();
  assert(!calls && exti.PR == 0x100);
  FdGpioInst_ChangeEvent(Rise, false);
  pending = exti.PR = 0x160;
  EXTI9_5_IRQHandler();
  assert(calls == 0x20 && exti.PR == 0x140);
  FdGpioInst_ChangeEvent(Rise, true);
  assert(exti.PR == 0x40);
  exti.PR = 0x100;
  EXTI9_5_IRQHandler();
  assert(calls == 0x20);
  FdGpioInst_Deinit(Dut);
  assert(!(exti.IMR & 0x20) && exti.PR == 0x20);
  assert(!FdGpioInst_ChangeEvent(Dut, true));
  FdGpioInst_Init(Drive);
  assert(gpio.BSRR == 0x100);
  gpio.ODR = 0x100;
  FdGpioInst_Toggle(Drive);
  assert(gpio.BSRR == 0x1000000);
  gpio.ODR = 0;
  FdGpioInst_Toggle(Drive);
  assert(gpio.BSRR == 0x100);
}
"""
    binary = self.root / "gpio_irq"
    subprocess.run(["cc", "-std=c11", "-I", self.out, "-I", Root / "fdlib/fd", "-x", "c", "-", "-o", binary],
                   input=fixture, text=True, check=True)
    subprocess.run([binary], check=True)

  def testPositionInterruptDispatch(self):
    self.Generate("""
from runpy import run_path
defaults = run_path("Dvp/platform/stm32/FdDrvCfg.py")["drvCfg"]
drvCfg = {key: defaults[key] for key in ("Hall", "Encoder")}
encoder = drvCfg["Encoder"]["instances"][0]
encoder.update(name="Shaft")
encoder["gpio"]["z"] = ("B", 8, "IN", None, "low")
drvCfg["Gpio"] = {"instances": [dict(name="Limit", gpio={"pin": ("B", 9, "IN", None, "low")},
                                     trigger="falling", irq={"gpio": 2})]}
""")
    fixture = """
#include <assert.h>
#include "Hall.h"
#include "Encoder.h"
#include "Gpio.h"
static struct { unsigned PR, IMR, RTSR, FTSR, EMR; } exti;
static struct { unsigned IDR; } gpio;
static struct { unsigned CNT; } timer;
typedef struct { unsigned CR1, CR2, SMCR, DIER, SR, EGR, CCMR1, CCER, PSC, ARR, CNT, CCR1, CCR2; } TIM_TypeDef;
static TIM_TypeDef hallTimer;
#define TIM3 (&hallTimer)
#define TIM_CR1_URS 4U
#define TIM_CR1_CEN 1U
#define TIM_CR2_TI1S 128U
#define TIM_CCER_CC1E 1U
#define TIM_EGR_UG 1U
#define TIM_DIER_CC1IE 2U
#define TIM_DIER_CC2IE 4U
#define TIM_CCMR1_CC1S 3U
#define TIM_CCMR1_OC2PE 2048U
#define TIM_CCMR1_OC2M 28672U
#define TIM_SMCR_TS_2 64U
#define TIM_SMCR_SMS_2 4U
#define TIM_SR_UIF 1U
#define TIM_SR_CC1IF 2U
#define TIM_SR_CC2IF 4U
#define TIM_SR_CC1OF 512U
static unsigned PeriphBusClk(TIM_TypeDef* t) { return 84000000; }
static void Error_Handler(void) { assert(0); }
static struct { unsigned EXTICR[4]; } config;
#define EXTI (&exti)
#define GPIOB (&gpio)
#define TIM2 (&timer)
#define SYSCFG (&config)
FdDrvAtomicState FdDrv_AtomicStart(void) { return 0; }
void FdDrv_AtomicEnd(FdDrvAtomicState state) {}
static unsigned changes, indices, limits, pending;
static void ApplyAck(unsigned mask) {
  assert(exti.PR == mask);
  pending &= ~mask;
  exti.PR = pending;
}
void FdGpioInst_Event(Limit, OnChange)(void) {
  ++limits;
  ApplyAck(0x200);
}
static unsigned elapsed, commutations;
void FdHallInst_Event(Dut, OnChange)(uint8_t previous, uint8_t current, uint32_t us) {
  elapsed = us;
  ++changes;
}
void FdHallInst_Event(Dut, OnCommutation)(void) {
  ++commutations;
}
void FdEncoderInst_Event(Shaft, OnIndex)(uint16_t position) {
  assert(position == 3);
  ++indices;
  ApplyAck(0x100);
}
"""
    hall = (self.out / "Hall.c").read_text()
    encoder = (self.out / "Encoder.c").read_text()
    fixture += hall[hall.index("FdHallHandle Dut;"):].replace(
      "__attribute__((weak)) void FdHall_Dut_OnCommutation(void) {}", "")
    fixture += encoder[encoder.index("FdEncoderHandle Shaft;"):encoder.index("void FdEncoder_Shaft_Init")]
    fixture += encoder[encoder.index("void FdEncoder_Shaft_Irq"):]
    gpio = (self.out / "Gpio.c").read_text()
    fixture += gpio[gpio.index("FdGpioHandle Limit;"):]
    system = (self.out / "System.c").read_text()
    fixture += system[system.index("void EXTI9_5_IRQHandler(void)"):]
    fixture += """
int main(void) {
  gpio.IDR = 1;
  FdHallInst_Init(Dut);
  assert(hallTimer.CR2 == 128 && hallTimer.SMCR == 68 && hallTimer.CCMR1 == 0x7803);
  assert(hallTimer.PSC == 83 && hallTimer.ARR == 65535 && hallTimer.DIER == 2);
  assert(FdHallInst_Read(Dut) == 1 && changes == 0);
  assert(FdHallInst_SetDelay(Dut, 10) && !FdHallInst_SetDelay(Dut, 65535));
  gpio.IDR = 17;
  hallTimer.SR = 2;
  FdHall_Dut_Irq();
  assert(changes == 1 && elapsed == UINT32_MAX && hallTimer.DIER == 6);
  hallTimer.SR = 4;
  FdHall_Dut_Irq();
  FdHall_Dut_Irq();
  assert(commutations == 1);
  hallTimer.CCR1 = 123;
  hallTimer.SR = 2;
  gpio.IDR = 16;
  FdHall_Dut_Irq();
  assert(elapsed == 123 && FdHallInst_Read(Dut) == 4);
  hallTimer.SR = 6;
  hallTimer.CNT = 1;
  FdHall_Dut_Irq();
  assert(!(hallTimer.SR & 4));
  hallTimer.SR = 6;
  hallTimer.CNT = 11;
  FdHall_Dut_Irq();
  assert(hallTimer.SR & 4);
  hallTimer.SR = 3;
  FdHall_Dut_Irq();
  assert(elapsed == UINT32_MAX);
  FdHallInst_ChangeEvent(Dut, false);
  assert(!hallTimer.DIER);
  FdGpioInst_Init(Limit);
  exti.IMR |= 0x100;
  pending = exti.PR = 0x700;
  timer.CNT = 5;
  Shaft.offset = 65534;
  EXTI9_5_IRQHandler();
  EXTI9_5_IRQHandler();
  assert(indices == 1 && limits == 1 && exti.PR == 0x400);
}
"""
    binary = self.root / "position_irq"
    subprocess.run(["cc", "-std=c11", "-I", self.out, "-I", Root / "fdlib/fd", "-x", "c", "-", "-o", binary],
                   input=fixture, text=True, check=True)
    subprocess.run([binary], check=True)

  def testTimerInterruptDispatch(self):
    self.Generate("""drvCfg = {"Timer": {"instances": [{"name": "Pulse", "tim": 2, "irq": {"tim": 2},
      "channels": [{"channel": 1, "mode": "compare"}, {"channel": 3, "mode": "compare"}]}]}}""")
    source = (self.out / "Timer.c").read_text()
    handler = source[source.index("void Pulse_tim2_irqhandler(void)"):]
    # Observe the actual SR write, then apply the peripheral's write-zero-to-clear rule.
    fixture = """
#include <assert.h>
#include <stdint.h>
typedef struct { uint32_t SR, DIER, CCER; } TIM_TypeDef;
static TIM_TypeDef registers;
#define TIM2 (&registers)
#define TIM_SR_UIF 1U
static unsigned calls;
void FdTimer_Pulse_OnPeriod(void) { calls = calls * 10 + 9; }
void FdTimer_Pulse_OnChannel(unsigned channel) { calls = calls * 10 + channel; }
""" + handler + """
int main(void) {
  registers.CCER = 0x101;
  registers.DIER = 0xD;
  registers.SR = 0x20F;
  Pulse_tim2_irqhandler();
  assert(calls == 93 && registers.SR == ~9U);
  registers.SR &= 0x20F;
  Pulse_tim2_irqhandler();
  assert(calls == 93 && registers.SR == 0x206);
  registers.DIER |= 2;
  registers.CCER &= ~1U;
  Pulse_tim2_irqhandler();
  assert(calls == 93 && registers.SR == ~2U);
}
"""
    binary = self.root / "irq"
    subprocess.run(["cc", "-std=c11", "-x", "c", "-", "-o", binary], input=fixture, text=True, check=True)
    subprocess.run([binary], check=True)

  def testDirectiveLocation(self):
    cfg = self.FirmwareDrivers() + '\ndrvCfg["Usb"]["irq"]["usb"] = "bad"'
    manifest = self.Generate(cfg)
    lines = (self.out / "usbd/usbd_conf.c").read_text().splitlines()
    line = next(i for i, text in enumerate(lines, 1) if "__FDGEN__IRQ_EN" in text)
    self.assertEqual(len(manifest["error"]), 1)
    self.assertIn(f"usbd_conf.c:{line}: IRQ 'OTG_FS': invalid priority 'bad'", manifest["error"][0])

  def testTimerVectors(self):
    for tim in (1, 2, 3, 4, 5, 9, 10, 11):
      cfg = {"Timer": {"instances": [{"name": "Pulse", "tim": tim, "irq": {"tim": 2},
                                       "channels": [{"channel": 1, "mode": "compare"}]}]}}
      self.assertEqual(self.Generate(f"drvCfg = {cfg}")["error"], [])
      source = (self.out / "Timer.c").read_text()
      self.assertIn("tim->SR & tim->DIER & 3U", source)
      self.assertIn("tim->SR = ~pending", source)
      self.assertNotIn("OnChannel(2)", source)
      if tim == 1:
        system = (self.out / "System.c").read_text()
        self.assertIn("TIM1_UP_TIM10_IRQHandler", system)
        self.assertIn("TIM1_CC_IRQHandler", system)
        self.assertIn("TIM_BDTR_MOE", source)

  def testUartResources(self):
    config = """
from runpy import run_path
drvCfg = {"Uart": run_path("Dvp/platform/stm32/FdDrvCfg.py")["drvCfg"]["Uart"]}
"""
    self.Generate(config)
    system = (self.out / "System.c").read_text()
    for vector in ("USART2", "DMA1_Stream5", "DMA1_Stream6"):
      self.assertIn(f"NVIC_SetPriority({vector}_IRQn, 5)", system)
      self.assertIn(f"void {vector}_IRQHandler", system)
    for change in (
        'drvCfg["Uart"]["instances"][0]["dma"]["rx"] = ("DMA1_STREAM5_CH3", "high")',
        'drvCfg["Uart"]["instances"][0]["gpio"]["rx"] = ("A", 3, "AF8_PP", None, "high")',
        'drvCfg["Uart"]["instances"].append(dict(drvCfg["Uart"]["instances"][0], name="Other"))',
        'drvCfg["Uart"]["instances"][0]["wordLength"] = 9'):
      with self.assertRaises(subprocess.CalledProcessError):
        self.Generate(config + change)
    with self.assertRaises(subprocess.CalledProcessError):
      self.Generate(config + """
instances = drvCfg["Uart"]["instances"]
instances[0].update(uart=1, gpio={"tx": ("A",9,"AF7_PP",None,"high"), "rx": ("A",10,"AF7_PP",None,"high")},
                    dma={"tx": ("DMA2_STREAM7_CH4","medium"), "rx": ("DMA2_STREAM2_CH4","high")})
instances.append(dict(instances[0], name="Other", uart=6,
                      gpio={"tx": ("C",6,"AF8_PP",None,"high"), "rx": ("C",7,"AF8_PP",None,"high")},
                      dma={"tx": ("DMA2_STREAM6_CH5","medium"), "rx": ("DMA2_STREAM2_CH5","high")}))
""")
    for index in (0, 16):
      with self.assertRaises(subprocess.CalledProcessError):
        self.Generate(f'drvCfg = {{"Uart": {{"instances": [dict(name="A", index=0, txBufSz=8, rxBufSz=8), '
                      f'dict(name="B", index={index}, txBufSz=8, rxBufSz=8)]}}}}', "host")

  def testUartDmaHandlers(self):
    self.Generate("""from runpy import run_path
drvCfg = {"Uart": run_path("Dvp/platform/stm32/FdDrvCfg.py")["drvCfg"]["Uart"]}
""")
    source = (self.out / "Uart.c").read_text()
    handlers = source[source.index("// Only enable IDLE"):source.index("bool FdUart_Dut_Init")]
    fixture = """
#include "Uart.h"
#include <assert.h>
typedef struct { unsigned CR, NDTR; uintptr_t M0AR; } DMA_Stream_TypeDef;
#ifdef TEST_IDLE
typedef struct { unsigned ISR, ICR; } USART_TypeDef;
#define USART_ISR_IDLE 16
#define USART_CR1_IDLEIE 16
#define USART_ICR_IDLECF 16
#define USART_ISR_ORE 1
#define USART_ISR_PE 2
#define USART_ISR_FE 4
#define USART_ISR_NE 8
#define USART_ICR_ORECF 1
#define USART_ICR_PECF 2
#define USART_ICR_FECF 4
#define USART_ICR_NECF 8
#else
typedef struct { unsigned SR, DR; } USART_TypeDef;
#endif
static DMA_Stream_TypeDef rx, tx;
static USART_TypeDef registers;
#define USART2 (&registers)
#define DMA1_Stream5 (&rx)
#define DMA1_Stream6 (&tx)
#define DMA_SxCR_EN 1
#define USART_SR_ORE 1
#define USART_SR_PE 2
#define USART_SR_FE 4
#define USART_SR_NE 8
#define __DMB() ((void)0)
FdDrvAtomicState FdDrv_AtomicStart(void) { return 0; }
void FdDrv_AtomicEnd(unsigned state) {}
"""
    for stream in (5, 6):
      for flag in ("HT", "TC", "TE", "DME", "FE"):
        name = f"{flag}{stream}"
        fixture += f"static unsigned {name};\n#define LL_DMA_ClearFlag_{name}(d) ({name}=0)\n"
        fixture += f"#define LL_DMA_IsActiveFlag_{name}(d) ({name})\n"
    fixture += handlers + """
int main(void) {
  FdCRing_Init(&Dut.rx, FdUart_Dut_rx, sizeof FdUart_Dut_rx);
  FdCRing_Init(&Dut.tx, FdUart_Dut_tx, sizeof FdUart_Dut_tx);
  Dut.kick = FdUart_Dut_kick;
  unsigned char bytes[128] = {0};
  for (unsigned i=0;i<64;++i) FdUart_Dut_dma.stage[i]=i;
  rx.NDTR=61;
  FdUart_Dut_Update(&Dut);
#ifdef TEST_IDLE
  assert(FdUartHandle_ReadAvailable(&Dut)==0);
  registers.ISR=USART_ISR_IDLE;
  FdUart_Dut_RxIrq();
  assert(registers.ICR==USART_ICR_IDLECF);
  registers.ISR=0;
#endif
  FdUart_Dut_RxIrq();
  assert(FdUartHandle_ReadAvailable(&Dut)==3);
  rx.NDTR=32;
  HT5=1;
#ifdef TEST_IDLE
  registers.ISR=USART_ISR_IDLE;
#endif
  FdUart_Dut_RxIrq();
#ifdef TEST_IDLE
  registers.ISR=0;
#endif
  FdUart_Dut_RxIrq();
  rx.NDTR=60;
  TC5=1;
  FdUart_Dut_RxIrq();
  assert(FdUartHandle_Read(&Dut,bytes,128)==68);
  for (unsigned i=0;i<68;++i) assert(bytes[i]==i%64);
  for (unsigned i=0;i<5;++i) {
    rx.NDTR=32;
    HT5=1;
    FdUart_Dut_RxIrq();
    rx.NDTR=64;
    TC5=1;
    FdUart_Dut_RxIrq();
  }
  assert(FdUartHandle_ReadAvailable(&Dut)==128);
  assert(FdUartHandle_Errors(&Dut)==188);
  HT5=TC5=1;
  FdUart_Dut_RxIrq();
  assert(FdUartHandle_Errors(&Dut)==189);
#ifdef TEST_IDLE
  registers.ISR=USART_ISR_ORE;
#else
  registers.SR=USART_SR_ORE;
#endif
  FdUart_Dut_RxIrq();
  assert(rx.NDTR==64 && FdUartHandle_Errors(&Dut)==190);
  for (unsigned i=0;i<256;++i) {
    assert(FdUartHandle_Write(&Dut,bytes,17)==17);
    assert(FdUartHandle_Write(&Dut,bytes,9)==9);
    unsigned transferred=0;
    while (FdUartHandle_Flush(&Dut)) {
      assert(tx.NDTR && tx.CR & DMA_SxCR_EN);
      transferred+=tx.NDTR;
      tx.NDTR=0;
      TC6=1;
      FdUart_Dut_TxIrq();
    }
    assert(transferred==26 && FdUartHandle_WriteAvailable(&Dut)==126);
  }
  assert(FdUartHandle_Write(&Dut,bytes,3)==3);
  tx.NDTR=1;
  TE6=1;
  FdUart_Dut_TxIrq();
  assert(FdCRing_Size(&Dut.tx)==1);
  FdUartHandle_Flush(&Dut);
  assert(tx.NDTR==1 && tx.CR & DMA_SxCR_EN);
}
"""
    binary = self.root / "dma"
    for flags in ([], ["-DTEST_IDLE"]):
      subprocess.run(["cc", "-std=c11", *flags, "-I", self.out, "-I", Root / "fdlib/fd", "-x", "c", "-", "-o", binary],
                     input=fixture, text=True, check=True)
      subprocess.run([binary], check=True, timeout=5)

  def testHostUart(self):
    self.Generate("""drvCfg = {"Uart": {"instances": [
      dict(name="Link", index=0, txBufSz=17, rxBufSz=13),
      dict(name="Aux", index=15, txBufSz=5, rxBufSz=5)]}}""", "host")
    self.BuildHostTimer("""
#include "Uart.h"
#include "SilServer.h"
#include <cassert>
using U = Fd::Link;
int main() {
  assert(U::Init() && Fd::Aux::Init());
  unsigned char bytes[17]{};
  assert(U::Write(bytes,17)==0 && U::Write(bytes,16)==16);
  assert(U::WriteAvailable()==0 && Fd::Aux::WriteAvailable()==4);
  asio::io_context io;
  tcp::socket peer(io), other(io);
  const auto ip = asio::ip::make_address("127.0.0.1");
  peer.connect({ip,5016});
  other.connect({ip,5031});
  peer.non_blocking(true);
  other.non_blocking(true);
  auto receive = [&](unsigned n) {
    unsigned total=0;
    for (unsigned i=0;i<100000 && total<n;++i) {
      U::Update();
      asio::error_code ec;
      total+=peer.read_some(asio::buffer(bytes+total,n-total),ec);
      assert(!ec || ec==asio::error::would_block);
    }
    assert(total==n);
  };
  receive(16);
  assert(U::WriteAvailable()==16);
  assert(Fd::Aux::Write(bytes,4)==4);
  for (unsigned i=0;i<100000;++i) {
    Fd::Aux::Update();
    asio::error_code ec;
    if (other.read_some(asio::buffer(bytes,4),ec)==4) break;
    assert(i!=99999 && ec==asio::error::would_block);
  }
  void *first,*second;
  uint16_t a,b;
  assert(U::WriteReserve(4,&first,&a,&second,&b) && a==1 && b==3);
  memset(first,42,a);
  memset(second,43,b);
  assert(!U::WriteCommit(5) && U::WriteCommit(2));
  receive(2);
  assert(bytes[0]==42 && bytes[1]==43);
  for (unsigned pass=0;pass<128;++pass) {
    for (unsigned i=0;i<16;++i) {
      const unsigned char value=pass+i;
      asio::write(peer,asio::buffer(&value,1));
      U::Update();
    }
    for (unsigned i=0;i<100000 && U::ReadAvailable()<12;++i) U::Update();
    assert(U::ReadAvailable()==12 && U::ReadReserve(&first,&a,&second,&b));
    assert(!U::ReadCommit(13) && U::ReadCommit(1));
    unsigned total=1;
    for (unsigned i=0;i<100000 && total<16;++i) {
      U::Update();
      total+=U::Read(bytes+total,16-total);
    }
    assert(total==16);
    for (unsigned i=1;i<16;++i) assert(bytes[i]==static_cast<unsigned char>(pass+i));
    assert(U::Write(bytes,16)==16);
    receive(16);
    assert(Fd::Aux::ReadAvailable()==0);
  }
  peer.close();
  for (unsigned i=0;i<1000;++i) U::Update();
  assert(U::Write(bytes,3)==3 && U::WriteAvailable()==13);
  peer.connect({ip,5016});
  peer.non_blocking(true);
  receive(3);
  U::Deinit();
  Fd::Aux::Deinit();
  assert(U::Init());
  U::Deinit();
}
""")

  def testHostTimerChannels(self):
    self.Generate("""drvCfg = {"Timer": {"instances": [{"name": "Pulse", "channels": [
      {"channel": 1, "mode": "pwm"}, {"channel": 2, "mode": "capture", "divider": 2},
      {"channel": 3, "mode": "compare", "event": True}]}]}}""", "host")
    self.BuildHostTimer("""
#include "Timer.h"
#include "SilTick.h"
#include <cassert>
#include <vector>
using T = Fd::Pulse;
static std::vector<unsigned> events;
void FdTimer_Pulse_OnPeriod() { events.push_back(0); }
void FdTimer_Pulse_OnChannel(unsigned n) { events.push_back(n); }
int main() {
  SilTick::Init(SilTick::Mode::EXTERNAL);
  auto& clock = SilTick::Instance();
  uint32_t value;
  bool high;
  assert(!T::Init(1000000) && !T::Reload(&value) && value == 999);
  assert(T::Channel(4, true) == FdTimer_InvalidArgument);
  assert(T::SetCompare(2, 5) == FdTimer_InvalidArgument);
  assert(T::SetCounter(1000) == FdTimer_OutOfRange);
  assert(!T::SetCompare(1, 250) && !T::SetCompare(3, 250));
  T::Enable(true);
  clock.AdvanceExt(249);
  assert(!T::Output(1, &high) && high);
  T::Input(2, true);
  T::Input(2, false);
  clock.AdvanceExt(1);
  assert(!T::Output(1, &high) && !high);
  T::Input(2, true);
  assert(!T::Capture(2, &value) && value == 250);
  assert((events == std::vector<unsigned>{3}));
  T::ChannelEvent(2, true);
  T::ChannelEvent(3, false);
  T::SetCompare(1, 500);
  assert(!T::Output(1, &high) && high);
  clock.AdvanceExt(750);
  assert(!T::Counter(&value) && value == 0);
  assert((events == std::vector<unsigned>{3, 0}));
  T::ChannelEvent(3, true);
  T::UpdateEvent(false);
  T::Input(2, false);
  T::Input(2, true);
  T::Input(2, false);
  clock.AdvanceExt(100);
  T::Input(2, true);
  assert(!T::Capture(2, &value) && value == 100);
  clock.AdvanceExt(900);
  assert((events == std::vector<unsigned>{3, 0, 2, 3}));
  T::UpdateEvent(true);
  T::SetCompare(3, 0);
  T::ChannelEvent(1, true);
  T::SetCompare(1, 0);
  clock.AdvanceExt(1000);
  assert((events == std::vector<unsigned>{3, 0, 2, 3, 0, 1, 3}));
  T::Channel(3, false);
  T::ChannelEvent(1, false);
  T::SetCounter(999);
  clock.AdvanceExt(1);
  assert(events.size() == 8 && events.back() == 0);
  T::Enable(false);
}
""")

  def testHostTimerScheduling(self):
    cfg = 'drvCfg = {"Timer": {"instances": [{"name": "Pulse"}]}}'
    self.assertEqual(self.Generate(cfg, "host")["error"], [])
    self.BuildHostTimer("""
#include "Timer.h"
#include "SilTick.h"
#include <cassert>
#include <vector>

static std::vector<uint64_t> deadlines;
void FdTimer_Pulse_OnPeriod() {
  deadlines.push_back(SilTick::Instance().Now());
  if (deadlines.size() == 4) Fd::Pulse::Enable(false);
}

int main() {
  SilTick::Init(SilTick::Mode::EXTERNAL);
  auto& clock = SilTick::Instance();
  Fd::Pulse::Init(1000);
  Fd::Pulse::Enable(true);
  clock.AdvanceExt(999999);
  Fd::Pulse::Enable(false);
  clock.AdvanceExt(1);
  assert(deadlines.empty());

  Fd::Pulse::Enable(true);
  clock.AdvanceExt(250000);
  Fd::Pulse::Enable(false);
  Fd::Pulse::Enable(true);
  Fd::Pulse::Enable(true);
  clock.AdvanceExt(999999);
  assert(deadlines.empty());
  clock.AdvanceExt(1);
  assert(deadlines.size() == 1 && deadlines.front() == 2250000);

  clock.AdvanceExt(250000);
  Fd::Pulse::Frequency(2000);
  clock.AdvanceExt(749999);
  assert(deadlines.size() == 1);
  clock.AdvanceExt(1);
  clock.AdvanceExt(1000000);
  clock.AdvanceExt(5000000);
  assert((deadlines == std::vector<uint64_t>{2250000, 3250000, 3750000, 4250000}));
  assert(clock.Empty());
}
""")

  def testConsumerTimer(self):
    cfg = 'drvCfg = {"Timer": {"instances": [{"name": "Pulse"}]}}\nbuildCfg = {"exclude": ["Timer"]}'
    self.assertEqual(self.Generate(cfg, "host")["error"], [])
    self.assertFalse((self.out / "Timer.cpp").exists())
    self.BuildHostTimer("""#include "Timer.h"
FdTimerHandle Pulse;
uint32_t FdTimer_Pulse_Frequency(FdTimerHandle* h, uint32_t freq) {
  return h == &Pulse ? freq : 0;
}
int main() { return Fd::Pulse::PeriodNs(1000) == 1000000 ? 0 : 1; }
""")
  def BuildHostTimer(self, source):
    (self.root / "main.cpp").write_text(source)
    (self.root / "CMakeLists.txt").write_text("""cmake_minimum_required(VERSION 3.25)
project(Replacement LANGUAGES CXX)
add_subdirectory(drivers)
add_executable(consumer main.cpp)
target_link_libraries(consumer PRIVATE "$<LINK_LIBRARY:WHOLE_ARCHIVE,fd_drv>")
enable_testing()
add_test(NAME replacement COMMAND consumer)
""")
    build = self.root / "build"
    subprocess.run(["cmake", "-S", self.root, "-B", build, "-G", "Ninja", f"-DFDLIB_DIR={Root / 'fdlib'}"], check=True)
    subprocess.run(["cmake", "--build", build], check=True)
    subprocess.run(["ctest", "--test-dir", build, "--output-on-failure"], check=True)

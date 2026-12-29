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
      ((Root / "ForgeDriveMC/FdDrvCfg.py").read_text() + '\ndrvCfg["Adc"] = {"instances": [{"name": "Aux", "adc": 1, "channels": [0]}]}', "stm32f401xc", "ADC1"),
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
    cfg = (Root / "ForgeDriveMC/FdDrvCfg.py").read_text()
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
    cfg = (Root / "ForgeDriveMC/FdDrvCfg.py").read_text() + '\npwm = drvCfg["Mc3p"]["instances"][0]["pwm"]\n'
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
#include "stm32f401xc.h"
#undef TIM1
static TIM_TypeDef timer;
#define TIM1 (&timer)
""" + masks + state + """
int main(void) {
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
        FdMc3p_MC3P1_WritePhaseState(NULL, u, v, w);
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
                      "-I", cmsis / "Device/ST/STM32F4xx/Include", "-x", "c", "-", "-o", exe],
                     input=test, text=True, check=True)
      subprocess.run([exe], check=True)

  def testStm32AcquisitionOrder(self):
    cfg = (Root / "ForgeDriveMC/FdDrvCfg.py").read_text() + """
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
    cfg = (Root / "ForgeDriveMC/FdDrvCfg.py").read_text() + """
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
    cfg = (Root / "ForgeDriveMC/FdDrvCfg.py").read_text() + '\nmc = drvCfg["Mc3p"]\ninst = mc["instances"][0]\n'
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
    cfg = (Root / "ForgeDriveMC/FdDrvCfg.py").read_text() + "\n"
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

  def testAdcOwnership(self):
    cfg = (Root / "ForgeDriveMC/FdDrvCfg.py").read_text() + """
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
    cfg = (Root / "ForgeDriveMC/FdDrvCfg.py").read_text() + '\ndrvCfg["Usb"]["irq"]["usb"] = "bad"'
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

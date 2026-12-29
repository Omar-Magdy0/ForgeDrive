"""FDGEN integration checks using the same entry point as the firmware build."""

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
    path = self.root / "Cfg.py"
    path.write_text(cfg, encoding="utf-8")
    subprocess.run([PythonExe, Root / "fdlib/driver/Gen/Gen.py", path, "-d", dev, "-o", self.out], check=True)
    return json.loads((self.out / ".fd_manifest").read_text())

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
      self.assertIn("LL_ADC_CLOCK_SYNC_PCLK_DIV4", source)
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
      path = self.root / "Cfg.py"
      path.write_text(cfg + change)
      result = subprocess.run([PythonExe, Root / "fdlib/driver/Gen/Gen.py", path, "-d", "stm32f401xc", "-o", self.out],
                              capture_output=True, text=True)
      self.assertNotEqual(result.returncode, 0)
      self.assertIn(diagnostic, result.stderr)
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

  def testInterfaceOnly(self):
    cfg = """
drvCfg = {
  "Mc3p": {"instances": [{"name": "Bridge"}], "vsScl": 60, "csScl": 50, "adcRes": 12},
  "Adc": {},
}
buildCfg = {"exclude": ["Mc3p"]}
"""
    self.assertEqual(self.Generate(cfg)["error"], [])
    self.assertIn("FdMc3p_Bridge_WriteTrap", (self.out / "Mc3p.h").read_text())
    self.assertTrue((self.out / "Adc.c").exists())
    self.assertFalse((self.out / "Mc3p.c").exists())

  def testDirectiveLocation(self):
    cfg = 'drvCfg = {"Timer": {"instances": [{"name": "Pulse", "tim": 2, "irq": {"tim": "bad"}}]}}'
    manifest = self.Generate(cfg)
    lines = (self.out / "Timer.c").read_text().splitlines()
    line = next(i for i, text in enumerate(lines, 1) if "__FDGEN__IRQ_EN" in text)
    self.assertEqual(len(manifest["error"]), 1)
    self.assertIn(f"Timer.c:{line}: IRQ 'TIM2': invalid priority 'bad'", manifest["error"][0])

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

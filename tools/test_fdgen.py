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

  def testConsumerTimer(self):
    cfg = 'drvCfg = {"Timer": {"instances": [{"name": "Pulse"}]}}\nbuildCfg = {"exclude": ["Timer"]}'
    self.assertEqual(self.Generate(cfg, "host")["error"], [])
    self.assertFalse((self.out / "Timer.cpp").exists())
    (self.root / "main.cpp").write_text("""#include "Timer.h"
FdTimerHandle Pulse;
uint32_t FdTimer_Pulse_Frequency(FdTimerHandle* h, uint32_t freq) {
  return h == &Pulse ? freq : 0;
}
int main() { return Fd::Pulse::PeriodNs(1000) == 1000000 ? 0 : 1; }
""")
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

"""Exercise G5 and PWM observations through the host Mc3p stdio transport."""

import subprocess
import unittest
from pathlib import Path


class StimulusTest(unittest.TestCase):
    def setUp(self):
        binary = Path(__file__).parent / "build/host/Mc3p/debug/dvp_Mc3p"
        self.dut = subprocess.Popen([binary], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True)
        self.addCleanup(self.dut.stdout.close)
        self.addCleanup(self.dut.wait, timeout=2)
        self.addCleanup(self.dut.stdin.close)
        self.assertEqual(self.command("G3"), "N25 Mc3p")

    def command(self, line):
        print(line, file=self.dut.stdin, flush=True)
        return self.dut.stdout.readline().rstrip("\n")

    def step(self, index):
        self.assertTrue(self.command("G1").startswith(f"T{index} "))
        declarations, reports = [], []
        for _ in range(20):
            line = self.dut.stdout.readline().rstrip("\n")
            if line.startswith("EEND "):
                self.assertEqual(line, f"EEND {len(declarations)}")
            elif line.startswith("REND "):
                self.assertEqual(line, f"REND {len(reports)}")
                return declarations, reports
            elif line.startswith("E"):
                declarations.append(line)
            elif line.startswith("R"):
                reports.append(line)
            else:
                self.fail(line)
        self.fail("Missing REND")

    def test_pwm(self):
        for index in range(1, 23):
            declarations, reports = self.step(index)
            if index in (20, 22):
                frequency, u, w = (10000, 25, 75) if index == 20 else (20000, 75, 25)
                self.assertEqual(declarations, [
                    f"E1 frequency_hz {frequency} T{frequency // 100}",
                    f"E2 duty_u_pct {u} T1", "E3 duty_v_pct 50 T1", f"E4 duty_w_pct {w} T1",
                ])
                self.assertEqual(reports, [f"R1 {frequency}", f"R2 {u}e0", "R3 5e1", f"R4 {w}e0"])

    def test_samples(self):
        self.assertEqual(self.command("G5 B321"), "T0")
        self.assertEqual(self.command("G5 A120 C4095 W200"), "T0")
        for args in ("", "B100 B101", "B100 Z1", "B100 C4096", "B100 A-1", "B100 W1.5", "B100 Cbad", "B100 123"):
            self.assertEqual(self.command("G5 " + args), "ERR Invalid sample")
        self.assertEqual(self.command("G5 B100 C"), "ERR Invalid command")
        for step in range(1, 6):
            _, reports = self.step(step)
        self.assertEqual(reports[3:], ["R4 321", "R5 200", "R6 -1928"])
        self.assertEqual(self.command("G2"), "T5")
        self.assertEqual(self.command("G5 B0"), "T5")
        self.assertEqual(self.command("G3"), "N25 Mc3p")


if __name__ == "__main__":
    unittest.main()

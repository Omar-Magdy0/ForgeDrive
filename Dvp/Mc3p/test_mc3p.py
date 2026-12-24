import unittest

import verify
from test_verify import Stream


class Commands(unittest.TestCase):
  def test_command_feedback(self):
    stream = Stream(
      b"BEGIN MC3P-MOCK\nCASE Trapezoidal\nRANGE Sector 1 1 id 1\nRANGE DutyU 8192 8192 Q15 8192\nREADY\n",
      b"CASE Space vector\nRANGE Sector 7 7 id 7\nRANGE DutyU 22527 22527 Q15 22527\n"
      b"RANGE DutyV 10239 10239 Q15 10239\nRANGE DutyW 10239 10239 Q15 10239\nREADY\n",
      b"CASE Float\nRANGE Mode 0 0 id 0\nREADY\n",
      b"CASE Bus voltage\nRANGE Multiplier 18022 18027 counts 18022\nRANGE Offset 2047 2048 counts 2048\n"
      b"RANGE GainError 0 1 milli 0\nRANGE OffsetError 0 1 mV 0\nREADY\n",
      b"CASE Phase current\nRANGE Multiplier 10813 10816 counts 10813\nRANGE Offset 2047 2048 counts 2048\n"
      b"RANGE GainError 0 1 milli 0\nRANGE OffsetError 0 1 mV 0\nREADY\nEND\n")
    report = {"results": []}
    verify.run(verify.Protocol(stream, lambda text: None, 1), report)
    self.assertTrue(report["completed"])
    self.assertEqual(stream.sent, b"START\n" + b"STEP\n" * 5)
    self.assertTrue(all(r["status"] == "passed" for r in report["results"]))
    self.assertEqual([r["measured"] for r in report["results"]],
                     ["1", "8192", "7", "22527", "10239", "10239", "0", "18022", "2048", "0", "0", "10813", "2048", "0", "0"])

import unittest

import verify
from test_verify import Stream


class Commands(unittest.TestCase):
  def test_command_feedback(self):
    stream = Stream(
      b"BEGIN MC3P-MOCK\nCASE Trapezoidal\nRANGE Sector 1 1 id 1\nRANGE DutyU 8192 8192 Q15 8192\nREADY\n",
      b"CASE Space vector\nRANGE Sector 7 7 id 7\nRANGE DutyU 22527 22527 Q15 22527\n"
      b"RANGE DutyV 10239 10239 Q15 10239\nRANGE DutyW 10239 10239 Q15 10239\nREADY\n",
      b"CASE Float\nRANGE Mode 0 0 id 0\nREADY\nEND\n")
    report = {"results": []}
    verify.run(verify.Protocol(stream, lambda text: None, 1), report)
    self.assertTrue(report["completed"])
    self.assertEqual(stream.sent, b"START\nSTEP\nSTEP\nSTEP\n")
    self.assertEqual([r["measured"] for r in report["results"]], ["1", "8192", "7", "22527", "10239", "10239", "0"])

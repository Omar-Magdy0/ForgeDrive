import io
import unittest

from Dvp.verify import read_step


class DvpTests(unittest.TestCase):
  def testReports(self):
    stream = io.BytesIO(b"OK\nT1 VoltageScale\nE1 gain 1e0 T3e-4\nE2 offset 5e-1 T5e-4\nR2 5005e-4\nR1 10004e-4\nOK\n")
    _, results = read_step(stream, 1, self.fail)
    self.assertFalse(results[1][-1])
    self.assertTrue(results[2][-1])

  def testTolerance(self):
    for suffix, observed, passed in ((b" T2", b"8", True), (b" T-2", b"12", True),
                                      (b" T2", b"13", False), (b"", b"11", False)):
      stream = io.BytesIO(b"OK\nT1 A\nE1 value 10" + suffix + b"\nR1 " + observed + b"\nOK\n")
      self.assertEqual(read_step(stream, 1, self.fail)[1][1][-1], passed)
    for suffix in (b"T", b"Tnan", b"T1 T2"):
      with self.assertRaises(ValueError):
        read_step(io.BytesIO(b"OK\nT1 A\nE1 value 10 " + suffix + b"\nOK\n"), 1, self.fail)

  def testExternalAndMixed(self):
    stream = io.BytesIO(b"OK\nT1 A\nE1 count >=2\nE2 text abc\nOK\n"
                        b"OK\nT2 B\nE1 count >=2\nE2 text abc\nR2 abc\nOK\nOK\nEND\n")
    calls = []

    def measure(test, idx, name, expected):
      calls.append((test, idx))
      return "1" if name == "count" else "abc"

    for idx in (1, 2):
      _, results = read_step(stream, idx, measure)
      self.assertFalse(results[1][-1])
      self.assertTrue(results[2][-1])
    self.assertEqual(calls, [("A", 1), ("A", 2), ("B", 1)])
    self.assertIsNone(read_step(stream, 3, self.fail))

  def testInvalid(self):
    for reply in (b"R0 1\n", b"R2 1\n", b"R1 1\nR1 1\n", b"R1 \n", b"R1 nan\n",
                  b"R1 1\nERR scan\n", b"R1 1\nT2 B\n", b"R1 1\nOK", b""):
      with self.subTest(reply=reply), self.assertRaises(ValueError):
        read_step(io.BytesIO(b"OK\nT1 A\nE1 count 1\n" + reply + b"OK\n"), 1, lambda *_: None)

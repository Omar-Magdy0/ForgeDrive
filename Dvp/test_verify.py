import io
import unittest

from Dvp.verify import read_count, read_step


class DvpTests(unittest.TestCase):
  def testLifecycle(self):
    stream = io.BytesIO(b"N2\nT1 Empty\nEEND\nREND\nT2 Next\nE1 count 1\nEEND\nR1 1\nREND\nEND\n")
    count = read_count(stream)
    self.assertEqual(count, 2)
    self.assertEqual(read_step(stream, 1, self.fail, count), ("Empty", {}))
    self.assertTrue(read_step(stream, 2, self.fail, count)[1][1][-1])
    self.assertIsNone(read_step(stream, 3, self.fail, count))

  def testUnexpectedTransitions(self):
    for reply in (b"N0\n", b"N01\n", b"N4294967295\n", b"OK\n", b"ERR Invalid command\n"):
      with self.subTest(reply=reply), self.assertRaises(ValueError):
        read_count(io.BytesIO(reply))
    for reply in (b"END\n", b"OK\nT1 A\n", b"ABORTED\n", b"T0\n", b"T2 B\n",
                  b"T1 A\nREND\n", b"T1 A\nE1 x 1\nR1 1\nEEND\nREND\n",
                  b"T1 A\nEEND\nE1 x 1\nREND\n", b"T1 A\nEEND\nEEND\nREND\n",
                  b"T1 A\nEEND\nEND\n", b"T1 A\nEEND\nABORTED\n", b"T1 A\nEEND\n"):
      with self.subTest(reply=reply), self.assertRaises(ValueError):
        read_step(io.BytesIO(reply), 1, self.fail, 2)
    with self.assertRaises(ValueError):
      read_step(io.BytesIO(b"T3 Extra\nEEND\nREND\n"), 3, self.fail, 2)

  def testTransmittedPrecision(self):
    stream = io.BytesIO(b"T1 Scale\nE1 offset 5e-1 T5000001e-10\nEEND\nR1 5005000001e-10\nREND\n")
    self.assertTrue(read_step(stream, 1, self.fail, 1)[1][1][-1])

  def testReports(self):
    stream = io.BytesIO(b"T1 VoltageScale\nE1 gain 1e0 T3e-4\nE2 offset 5e-1 T5e-4\nEEND\nR2 5005e-4\nR1 10004e-4\nREND\n")
    _, results = read_step(stream, 1, self.fail, 2)
    self.assertFalse(results[1][-1])
    self.assertTrue(results[2][-1])

  def testTolerance(self):
    for suffix, observed, passed in ((b" T2", b"8", True), (b" T-2", b"12", True),
                                      (b" T2", b"13", False), (b"", b"11", False)):
      stream = io.BytesIO(b"T1 A\nE1 value 10" + suffix + b"\nEEND\nR1 " + observed + b"\nREND\n")
      self.assertEqual(read_step(stream, 1, self.fail, 2)[1][1][-1], passed)
    for suffix in (b"T", b"Tnan", b"T1 T2"):
      with self.assertRaises(ValueError):
        read_step(io.BytesIO(b"T1 A\nE1 value 10 " + suffix + b"\nEEND\nREND\n"), 1, self.fail, 2)

  def testExternalAndMixed(self):
    stream = io.BytesIO(b"T1 A\nE1 count >=2\nE2 text abc\nEEND\nREND\n"
                        b"T2 B\nE1 count >=2\nE2 text abc\nEEND\nR2 abc\nREND\nEND\n")
    calls = []

    def measure(test, idx, name, expected):
      calls.append((test, idx))
      return "1" if name == "count" else "abc"

    for idx in (1, 2):
      _, results = read_step(stream, idx, measure, 2)
      self.assertFalse(results[1][-1])
      self.assertTrue(results[2][-1])
    self.assertEqual(calls, [("A", 1), ("A", 2), ("B", 1)])
    self.assertIsNone(read_step(stream, 3, self.fail, 2))

  def testInvalid(self):
    for reply in (b"R0 1\n", b"R2 1\n", b"R1 1\nR1 1\n", b"R1 \n", b"R1 nan\n",
                  b"R1 1\nERR scan\n", b"R1 1\nT2 B\n", b"R1 1\nOK", b"OK\n", b""):
      with self.subTest(reply=reply), self.assertRaises(ValueError):
        read_step(io.BytesIO(b"T1 A\nE1 count 1\nEEND\n" + reply + b"REND\n"), 1, lambda *_: None, 2)

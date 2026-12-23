import json
import os
import tempfile
import unittest
import xml.etree.ElementTree as ET
from pathlib import Path

import verify


class Stream:
  def __init__(self, *chunks):
    self.chunks = list(chunks)
    self.sent = bytearray()

  def write(self, data):
    self.sent.extend(data[:2])
    return min(len(data), 2)

  def read(self, size, timeout):
    if not self.chunks:
      return b""
    data = self.chunks[0][:size]
    self.chunks[0] = self.chunks[0][size:]
    if not self.chunks[0]:
      self.chunks.pop(0)
    return data


class Verification(unittest.TestCase):
  def setUp(self):
    self.report = dict(results=[], completed=False, status="error")

  def protocol(self, *chunks):
    self.stream = Stream(*chunks)
    return verify.Protocol(self.stream, lambda text: None, 1)

  def test_multiple_expectations(self):
    link = self.protocol(b"BE", b"GIN A\nCASE Main\nEXPECT No glitches\nRANGE Rate 0.5 1 Hz\n",
                         b"RANGE Count 8 10 ticks 11\nEXPECT Optional\nREADY\nEND\n")
    answers = iter(["y", "0.5", "s"])

    def observe(item):
      self.assertEqual(self.stream.sent, b"START\n")
      return next(answers)

    verify.run(link, self.report, observe)
    self.assertEqual(self.stream.sent, b"START\nSTEP\n")
    with tempfile.TemporaryDirectory() as tmp:
      directory = Path(tmp)
      self.assertEqual(verify.save(directory, self.report), 1)
      suite = ET.parse(directory / "verification.xml").getroot()
      self.assertEqual([suite.get(k) for k in ("tests", "failures", "skipped")], ["4", "1", "1"])
      self.assertEqual(json.loads((directory / "result.json").read_text())["status"], "failed")

  def test_framing(self):
    link = self.protocol(b"x" * 63 + b"\n", b"x" * 64, b"more\nEND\n")
    self.assertEqual(link.receive(), "x" * 63)
    with self.assertRaises(ValueError):
      link.receive()
    self.assertEqual(link.receive(), "END")
    with self.assertRaises(TimeoutError):
      link.receive()

  def test_malformed(self):
    for line in (b"\xff", b"\0", b"CASE A\r", b"", b"BEGIN B", b"END", b"CASE A\nREADY",
                 b"CASE A\nRANGE F 2 1 Hz", b"CASE A\nRANGE F nan 1 Hz", b"ERROR reset"):
      with self.subTest(line=line), self.assertRaises(ValueError):
        verify.run(self.protocol(b"BEGIN A\n" + line + b"\n"), self.report)
      self.assertEqual(self.stream.sent, b"START\n")

  def test_abort(self):
    link = self.protocol(b"BEGIN A\nCASE Main\nEXPECT Stable\nREADY\nABORTED\n")
    verify.run(link, self.report, lambda item: "q")
    self.assertEqual(self.stream.sent, b"START\nABORT\n")
    self.assertEqual(self.report["status"], "incomplete")
    with tempfile.TemporaryDirectory() as tmp:
      self.assertEqual(verify.save(Path(tmp), self.report), 2)
      self.assertIsNotNone(ET.parse(Path(tmp) / "verification.xml").find("testcase/error"))

  def test_missing_end(self):
    with self.assertRaises(TimeoutError):
      verify.run(self.protocol(b"BEGIN A\nCASE Main\nRANGE F 0 1 Hz 1\nREADY\n"), self.report)
    self.assertFalse(self.report["completed"])
    self.assertEqual(self.stream.sent, b"START\nSTEP\n")


@unittest.skipUnless(os.name == "posix", "Needs a pseudo-terminal")
class SerialSession(unittest.TestCase):
  def test_serial(self):
    import importlib.util
    import pty
    import select
    import threading
    from unittest.mock import patch

    if not importlib.util.find_spec("serial"):
      self.skipTest("Install pyserial to exercise the serial transport")
    master, slave = pty.openpty()
    commands = []

    def device():
      for response in (b"BEGIN SIM\nCASE Observe\nEXPECT Stable\nRANGE F 2 3 Hz\nREADY\n", b"END\n"):
        command = bytearray()
        while not command.endswith(b"\n"):
          if not select.select([master], [], [], 2)[0]:
            return
          command.extend(os.read(master, 64))
        commands.append(bytes(command))
        os.write(master, response)

    thread = threading.Thread(target=device)
    thread.start()
    try:
      with tempfile.TemporaryDirectory() as tmp, patch("builtins.input", side_effect=["y", "3.1"]):
        out = Path(tmp) / "serial"
        self.assertEqual(verify.main(["--port", os.ttyname(slave), "--output", str(out), "--timeout", "2"]), 1)
        self.assertEqual(commands, [b"START\n", b"STEP\n"])
        self.assertEqual(ET.parse(out / "verification.xml").getroot().get("failures"), "1")
    finally:
      thread.join()
      os.close(master)
      os.close(slave)


class FailureReport(unittest.TestCase):
  def test_disconnected_after_step(self):
    from unittest.mock import patch

    stream = Stream(b"BEGIN SIM\nCASE First\nRANGE F 1 1 Hz 1\nREADY\n")
    stream.close = lambda: None
    with tempfile.TemporaryDirectory() as tmp, patch("verify.connect", return_value=stream):
      out = Path(tmp) / "failure"
      self.assertEqual(verify.main(["--port", "mock", "--output", str(out)]), 2)
      self.assertEqual(stream.sent, b"START\nSTEP\nABORT\n")
      self.assertEqual(ET.parse(out / "verification.xml").getroot().get("errors"), "1")
      self.assertEqual(json.loads((out / "result.json").read_text())["status"], "error")

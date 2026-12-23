import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock, patch

import verify


class TimerFeedback(unittest.TestCase):
  def test_same_feedback_over_both_links(self):
    import sys

    frames = [
      b"BEGIN TIM-2\nCASE Initialized\nRANGE Periods 0 0 count 0\nREADY\n",
      b"CASE 2000 Hz\nRANGE Periods 195 205 count 200\nREADY\n",
      b"CASE 4000 Hz\nRANGE Periods 390 410 count 400\nREADY\n",
      b"CASE Stopped\nRANGE Periods 0 0 count 0\nREADY\nEND\n",
    ]
    peer = Mock()
    peer.recv.side_effect = frames
    peer.send.side_effect = len
    device = Mock(product="Dvp USB")
    device.read.side_effect = frames
    device.write.side_effect = lambda endpoint, data, timeout: len(data)
    usb = Mock()
    usb.core.find.return_value = [device]
    with tempfile.TemporaryDirectory() as tmp, patch("socket.create_connection", return_value=peer) as connect, \
         patch.dict(sys.modules, {"usb": usb, "usb.core": usb.core, "usb.util": usb.util}):
      reports = []
      for link in ("host", "usb"):
        out = Path(tmp) / link
        self.assertEqual(verify.main(["--" + link, "--firmware", "timer2", "--output", str(out)]), 0)
        report = json.loads((out / "result.json").read_text())
        self.assertEqual(report["firmware"], "timer2")
        self.assertEqual([r["measured"] for r in report["results"]], ["0", "200", "400", "0"])
        reports.append((report["results"], (out / "transcript.log").read_text(), (out / "verification.xml").read_text()))
      self.assertEqual(*reports)
    connect.assert_called_once_with(("127.0.0.1", 5001), timeout=5)
    self.assertEqual([call.args[0] for call in peer.send.call_args_list], [b"START\n"] + [b"STEP\n"] * 4)
    peer.close.assert_called_once()

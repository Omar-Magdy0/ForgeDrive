import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from Usb import check


class ControlStream(unittest.TestCase):
  def test_peer_rejects_wrong_marker(self):
    self.assertEqual(check.observe({"description": "Received exact 64-byte frame", "case": "corrupt"}), "n")

  def test_bulk_session(self):
    import sys
    from unittest.mock import Mock

    device = Mock(product="Dvp USB")
    device.write.side_effect = lambda endpoint, data, timeout: len(data)
    device.read.side_effect = [
      b"BEGIN USB-STREAM\nCASE Control link\n",
      b"RANGE Connected 1 1 bool 1\nREADY\n",
      b"CASE 0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuv\n",
      b"EXPECT Received exact 64-byte frame\n",
      b"RANGE TXRestored 1 1 bool 1\nREADY\n",
      b"END\n",
    ]
    usb = Mock()
    usb.core.find.return_value = [device]
    with patch.dict(sys.modules, {"usb": usb, "usb.core": usb.core, "usb.util": usb.util}), tempfile.TemporaryDirectory() as tmp:
      out = Path(tmp) / "stream"
      self.assertEqual(check.main(["--usb", "--output", str(out)]), 0)
      self.assertEqual(json.loads((out / "result.json").read_text())["device"], "usbxch")
    device.set_configuration.assert_called_once()
    self.assertEqual([call.args for call in device.write.call_args_list], [(1, b"START\n"), (1, b"STEP\n"), (1, b"STEP\n")])
    self.assertTrue(all(call.args == (0x81, 64) for call in device.read.call_args_list))
    usb.util.dispose_resources.assert_called_once_with(device)

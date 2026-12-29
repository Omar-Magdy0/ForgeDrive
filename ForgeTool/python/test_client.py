"""Run with unittest. Set FORGETOOL_TEST_SIL=1 for an isolated host simulator."""
import os
import tempfile
import unittest
from pathlib import Path
from unittest.mock import Mock

from forgetool import Client, Device, Error, Timeout


class ClientTests(unittest.TestCase):
    def test_closed(self):
        with self.assertRaises(Error):
            Client().comm.List()

    def test_ambiguous(self):
        client = Client()
        client.Call = Mock(return_value={"rpc": {"one": {"product": "X"}, "two": {"product": "X"}}})
        with self.assertRaises(Error):
            client.comm.Device("X")

    def test_usb(self):
        client = Client()
        client.Call = Mock(side_effect=[
            {"items": [{"id": "usb:1:4"}]}, {"id": "usb:1:4"},
            {"rpc": {"usb:1:4": {"session": 1, "loading": False, "busy": False, "identification": "Identified"}}},
            {"rpc": {"usb:1:4": {"session": 1}}}, {"status": "disconnecting"}
        ])
        device = client.comm.usb.Connect(client.comm.usb.Discover()[0]["id"])
        client.comm.usb.Disconnect(device)
        client.Call.assert_called_with("comm", "usb/disconnect", id="usb:1:4")

    def test_no_retry(self):
        client = Client(timeout=0.01)
        client.Call = Mock(side_effect=[{"rpc": {"one": {"session": 1}}}, {"operation": 4},
                                        {"status": "pending"}, {"status": "pending"}])
        with self.assertRaises(Timeout):
            Device(client, "one", 1).rpc.Invoke("SetValue", {"value": 3})
        self.assertEqual([c.args[0] for c in client.Call.call_args_list].count("rpc"), 1)


@unittest.skipUnless(os.getenv("FORGETOOL_TEST_SIL"), "requires isolated SIL")
class SilTests(unittest.TestCase):
    def test_session(self):
        import h5py
        with tempfile.TemporaryDirectory() as directory, Client() as first, Client() as second:
            dev = first.comm.tcp.Connect("127.0.0.1", 5001)
            try:
                peer = second.comm.Device("Fdmc")
                self.assertIn(dev.id, second.comm.List())
                self.assertIn("Fdmc.Fdmc", dev.rpc.Services())
                self.assertIn("kp", dev.rpc.Describe("GetPid")["response"])
                self.assertTrue(dev.Status()["resolved"])
                with self.assertRaises(Error):
                    dev.rpc.Invoke("GetPid", {"invalid": 1})
                dev.rpc.Load(Path(__file__).resolve().parents[2] / "ForgeDriveMC/Fdmc/Fdmc.proto")
                self.assertEqual(dev.Status()["resolution"], "Manual schema")
                setpoint = dev.rpc.Invoke("GetSetpoint")
                dev.rpc.Rmw("Setpoint", changes={"val": setpoint["val"]})
                self.assertEqual(setpoint, dev.rpc.Invoke("GetSetpoint"))
                key = {"type": "PidType_CQ"}
                pid = dev.rpc.Invoke("GetPid", key)
                with self.assertRaises(Error):
                    dev.rpc.Rmw("Pid", args=key, changes={"type": "PidType_CD"})
                try:
                    dev.rpc.Rmw("Pid", args=key, changes={"kp": 0.25})
                    updated = peer.rpc.Invoke("GetPid", key)
                    self.assertEqual(updated, dict(pid, kp=0.25))
                finally:
                    dev.rpc.Invoke("SetPid", pid)
                self.assertIn(dev.id, first.state.Comm()["connections"])
                self.assertTrue(first.history.List())
                self.assertTrue(first.logs.List())
                dev.rpc.Select("GetPid")
                self.assertEqual(dev.Status()["selected"], "Fdmc.Fdmc.GetPid")
                first.launch.Start(dev)
                self.assertIn(dev.id, second.launch.List())
                self.assertTrue(first.state.Gui()["windows"])
                daq = dev.daq
                daq.WaitReady()
                daq.Refresh()
                signals = daq.Signals()
                self.assertTrue(signals)
                path = Path(directory) / "continuous.h5"
                with self.assertRaisesRegex(ValueError, "experiment"):
                    with daq.Record(path, signals=["Cd", "Cq", "Omega"], deflate=1):
                        first._Wait(lambda: peer.daq.Status()["written"] or None, "samples")
                        self.assertTrue(peer.daq.Status()["recording"])
                        self.assertTrue(peer.rpc.Invoke("GetPid", key))
                        with self.assertRaises(Error):
                            peer.daq.Stop(0)
                        with self.assertRaises(Error):
                            peer.daq.Start(path)
                        daq.Configure(0, 0, decimation=2)
                        raise ValueError("experiment")
                status = daq.Status()
                self.assertFalse(status["recording"])
                self.assertEqual(status["accepted"], status["written"])
                with h5py.File(path) as file:
                    self.assertEqual(sum(len(g["signals/counter"]) for g in file["groups"].values()), status["written"])
                    self.assertEqual(file["groups/stream_0/signals/1_Cq"].compression, "gzip")
                snapshot = Path(directory) / "snapshot.h5"
                daq.Export(snapshot)
                with h5py.File(snapshot) as file:
                    self.assertTrue(len(file["groups"]))
                daq.Arm(0, 4, level=1.0, postUs=10000)
                daq.WaitCapture(0, timeout=5)
                capture = Path(directory) / "trigger.h5"
                daq.Export(capture)
                with h5py.File(capture) as file:
                    self.assertTrue(len(file["groups"]))
                daq.Arm(0, 0, level=1e9)
                with self.assertRaises(Timeout):
                    daq.WaitCapture(0, timeout=0.1)
                first.launch.Stop(dev)
                self.assertNotIn(dev.id, second.launch.List())
            finally:
                first.comm.tcp.Disconnect(dev)
            first._Wait(lambda: dev.id not in first.comm.List() or None, "disconnect")
            with self.assertRaises(Error):
                dev.Status()


if __name__ == "__main__":
    unittest.main()

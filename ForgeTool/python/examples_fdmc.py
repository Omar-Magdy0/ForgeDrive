"""Run against an established, isolated ForgeDriveMC SIL session."""
from pathlib import Path
from time import sleep
from tempfile import TemporaryDirectory

from forgetool import Client, Device

CURRENT_Q = {"type": "PidType_CQ"}
PROFILE = {"kp": 0.25, "ki": 0.01}


def experiment(dev: Device, directory: Path) -> None:
    import h5py
    import numpy as np

    daq = dev.daq
    daq.WaitReady()
    original = dev.rpc.Invoke("GetPid", CURRENT_Q)
    try:
        dev.rpc.Rmw("Pid", args=CURRENT_Q, changes=PROFILE)
        trace = directory / "experiment.h5"
        with daq.Record(trace, signals=["Cd", "Cq", "Omega"], batches=32):
            sleep(2)
        print(daq.Status())
        with h5py.File(trace) as file:
            current = file["groups/stream_0/signals/1_Cq"][:]
            print("Cq RMS (A)", np.sqrt(np.mean(np.square(current, dtype=np.float64))))
        daq.Arm(0, 4, level=1.0, preUs=10000, postUs=10000)
        daq.WaitCapture(0, timeout=5)
        daq.Export(directory / "trigger.h5")
    finally:
        dev.rpc.Invoke("SetPid", original)


if __name__ == "__main__":
    with Client() as ft, TemporaryDirectory() as root:
        print(ft.comm.List())
        device = ft.comm.Device("Fdmc")
        print(device.rpc.Invoke("GetModel"))
        experiment(device, Path(root))

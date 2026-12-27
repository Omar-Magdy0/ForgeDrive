"""Compare the headless SIL recording with the model output in a fresh directory."""
from pathlib import Path
import subprocess
import sys
import tempfile

import h5py
import numpy as np

STATE = ("time_ns ip0 ip1 ip2 vp0 vp1 vp2 vn vinv0 vinv1 vinv2 rinv0 rinv1 rinv2 "
         "Lself0 Lself1 Lself2 Lmut0 Lmut1 Lmut2 dPsim_dTheta0 dPsim_dTheta1 dPsim_dTheta2 "
         "theta omega alignment_torque reluctance_torque load_torque").split()
PARAM = ("time_ns vcc Rs Ls Lm Ms FluxLinkage PP rotorOffset Motor_J Motor_B inv_Ron "
         "inv_Roff inv_alpha load_J load_B").split()


def check_group(file, name, columns, values):
    group = file["groups"][name]
    assert group.attrs["dropped_rows"] == 0
    assert file["metadata"].attrs[name + "_column_names"] == ",".join(columns)
    assert set(group["signals"]) == set(columns[1:])
    assert group["time_ns"].dtype == np.int64
    np.testing.assert_array_equal(group["time_ns"][:], values[:, 0])
    for index, field in enumerate(columns[1:], 1):
        signal = group["signals"][field]
        assert signal.dtype == np.float32
        assert signal.compression == "gzip" and signal.compression_opts == 3
        assert signal.attrs["unit"]
        assert signal.attrs["scale"] == 1 and signal.attrs["offset"] == 0
        np.testing.assert_array_equal(signal[:], values[:, index].astype(np.float32))


def verify(directory):
    for session, count in enumerate((2053, 7)):
        reference = np.loadtxt(directory / f"{session}.csv", delimiter=",", ndmin=2)
        assert reference.shape == (count, len(STATE))
        with h5py.File(directory / f"{session}.h5") as file:
            assert file.attrs["schema_version"] == 1
            assert file["metadata"].attrs["clock"] == "simulation"
            assert file["metadata"].attrs["application"] == "ForgeDriveMC SIL"
            assert set(file["groups"]) == {"sil_state", "sil_param"}
            check_group(file, "sil_state", STATE, reference)
            check_group(file, "sil_param", PARAM, np.array([[
                reference[0, 0], (36, 24)[session], 0.25, 0.0008, 0.0002, 0.0008 / 3,
                0.025, 6, 0.1, 8e-5, 0.01, 0.008, 1e6, 0, 0.001, 0.002
            ]]))
            time = file["groups/sil_state/time_ns"][:]
            if session == 0:
                assert time[512] - time[511] == 50000
                assert time[1100] == 50000 and time[1100] < time[1099]
                assert time[1500] - time[1499] == 25000
            print(f"Session {session}: verified {count} state rows and one parameter snapshot")
    with h5py.File(directory / "invalid.h5") as file:
        assert len(file["groups/sil_state/time_ns"]) == 1
    with h5py.File(directory / "shutdown.h5") as file:
        state = file["groups/sil_state"]
        assert len(state["time_ns"]) >= 1025
        assert all(len(signal) == len(state["time_ns"]) for signal in state["signals"].values())
        assert len(file["groups/sil_param/time_ns"]) == 1
    with h5py.File(directory / "empty.h5") as file:
        assert all(len(group["time_ns"]) == 0 for group in file["groups"].values())


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        subprocess.run([Path(sys.argv[1]).resolve()], cwd=directory, check=True)
        verify(Path(directory))

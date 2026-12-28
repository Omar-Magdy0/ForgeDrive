"""Check rtplot recordings against raw SIL steps and held captures."""
from pathlib import Path
import subprocess
import sys
import tempfile

import h5py
import numpy as np


def check_sil(path, expected, mode):
    with h5py.File(path) as file:
        assert file.attrs["schema_version"] == 1
        metadata = file["metadata"].attrs
        assert metadata["source"] == "rtplot" and metadata["mode"] == mode
        assert set(file["groups"]) == {"shared"}
        group = file["groups/shared"]
        assert group.attrs["dropped_rows"] == 0
        np.testing.assert_array_equal(group["time_ns"][:], expected[:, 0] * 1000)
        signals = group["signals"]
        assert set(signals) == {"signal_0", "signal_7", "signal_26", "gap_before"}
        for index, (key, name, unit) in enumerate([
            ("signal_0", "Ia", "A"), ("signal_7", "Va", "V"), ("signal_26", "Te", "N.m")
        ], 1):
            assert metadata[key] == name and signals[key].attrs["unit"] == unit
            assert signals[key].dtype == np.float64
            assert signals[key].compression == ("gzip" if mode == "capture" else None)
            np.testing.assert_array_equal(signals[key][:], expected[:, index])
        gaps = np.r_[False, np.diff(expected[:, 0]) < 0]
        np.testing.assert_array_equal(signals["gap_before"][:], gaps)
        if mode == "capture":
            assert metadata["decimation"] == "4"


def verify(directory):
    raw = np.loadtxt(directory / "reference.csv", delimiter=",")
    assert raw.shape == (2063, 4)
    check_sil(directory / "continuous.h5", raw[:2060], "continuous")
    check_sil(directory / "second.h5", raw[2060:], "continuous")
    window = raw[:1000:4]
    check_sil(directory / "window.h5", window[(window[:, 0] >= 46000) & (window[:, 0] <= 50000)], "capture")
    with h5py.File(directory / "trigger.h5") as file:
        assert file["metadata"].attrs["trigger_us"] == "3"
        group = file["groups/shared"]
        np.testing.assert_array_equal(group["time_ns"][:], np.arange(1, 6) * 1000)
        np.testing.assert_array_equal(group["signals/signal_1"][:], np.arange(1, 6))
        assert "signal_0" not in group["signals"]
    with h5py.File(directory / "trigger-1.h5") as file:
        assert "signal_0" in file["groups/shared/signals"]
    with h5py.File(directory / "live.h5") as file:
        assert file["metadata"].attrs["mode"] == "continuous"
    with h5py.File(directory / "live-1.h5") as file:
        assert file["metadata"].attrs["mode"] == "capture"
        np.testing.assert_array_equal(file["groups/shared/signals/signal_1"][:], np.arange(1, 6))
    with h5py.File(directory / "signals-1.h5") as file:
        assert file["metadata"].attrs["trigger_us"] == "3"
        np.testing.assert_array_equal(file["groups/shared/time_ns"][:], np.arange(1, 6) * 1000)
    with h5py.File(directory / "independent.h5") as file:
        assert file["metadata"].attrs["signal_0"] == "voltage/1"
        group = file["groups/channel_0"]
        np.testing.assert_array_equal(group["time_ns"][:], [2000, 3000, 5000])
        np.testing.assert_array_equal(group["signals/signal_0"][:], [1, 2, 3])
        np.testing.assert_array_equal(group["signals/gap_before"][:], [0, 1, 0])
        np.testing.assert_array_equal(file["groups/channel_1/time_ns"][:], [7000])
    with h5py.File(directory / "shutdown.h5") as file:
        group = file["groups/shared"]
        count = len(group["time_ns"])
        assert count >= 1025
        assert all(len(signal) == count for signal in group["signals"].values())
    print("Verified continuous SIL, paused window, held trigger, independent clocks and shutdown")


if __name__ == "__main__":
    with tempfile.TemporaryDirectory() as directory:
        subprocess.run([Path(sys.argv[1]).resolve()], cwd=directory, check=True)
        verify(Path(directory))

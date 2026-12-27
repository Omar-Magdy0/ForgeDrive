# HDF5 signal recording

Link the host-only `hdfUtil` target after defining `etl::etl` and adding
`fdlib/util/HdfUtil` with CMake. It requires C++17, lock-free host atomics,
threads and HDF5 C++. The fdlib Debug tests discover HDF5 automatically.
Set `FD_TEST_HDF=OFF` to skip discovery.

## Recording contract

One producer owns a recorder. Configure groups and signals in acquisition order.
Use a typed null pointer for each signal's `Column` type. Open creates a new
file exclusively by default. Set `overwrite` to true to truncate an existing
file. A failed creation can leave a partial file.

```cpp
#include "HdfUtil.h"

HdfUtil::Recorder recorder;
HdfUtil::Group group{"motor", {{"current", "A", static_cast<const int16_t*>(nullptr), 0.01}}};
if (!recorder.Open("run.h5", {group})) return false;
int64_t timeNs[] = {0, 1000, 3000};
int16_t raw[] = {42, 43, 45};
HdfUtil::Column columns[] = {raw};
auto status = recorder.Append(0, timeNs, 3, columns, 1);
bool complete = recorder.Close();
return complete && status == HdfUtil::Result::Accepted;
```

Submit raw samples before visualization decimation. Each column and timestamp
array must contain at least the requested row count. Append copies the batch
before returning. The caller can immediately reuse the arrays. Invalid group,
type, pointer, count or batch size returns `Invalid`. A full queue rejects the
entire incoming batch with `Full` and increments the group's `Dropped` count.
Include any upstream gaps in the actual timestamps.

The queue holds eight batches by default. Each of the nine physical slots
reserves `batchRows` times the widest group's row size including eight bytes
for time. The default limit is 1024 rows per batch. A worker polls the queue
at idle intervals of 1 ms. Append performs bounded copies and ring publication.
The recorder serializes its HDF5 operations across instances. Coordinate
external HDF5 access separately when using a non-thread-safe library.

Stop acquisition and synchronize with the producer before calling Flush or
Close. Flush waits for queued writes and flushes HDF5 buffers. Close drains,
writes loss counts, flushes, closes and joins the worker. Destruction calls
Close. Check Close explicitly for finalization errors. Append returns Failed
after a worker error. Error reports the first failure after Open or Close.
An accepted batch is pending until written. Treat failed recordings as partial
because a write can fail between columns.

## Schema version 1

- Root attribute `schema_version` is numeric and equals 1.
- `/metadata` holds application string attributes.
- `/groups/<group>` has a final unsigned 64-bit `dropped_rows` attribute
  counting rows rejected by the queue.
- `/groups/<group>/time_ns` stores signed 64-bit nanoseconds on the caller's
  clock. Document clock origins in metadata. Each group has its own clock.
- `/groups/<group>/signals/<name>` stores one raw value per timestamp.
  Attributes `unit`, `scale` and `offset` describe the physical value
  `raw * scale + offset`. Defaults are 1 and 0 for scale and offset.

Use single-component ASCII names and UTF-8 string values. Datasets are
one-dimensional, extensible and little-endian. Integer types support signed
and unsigned 8, 16, 32 and 64 bits. Floating types support IEEE 32 and 64 bits.
Chunks default to 1024 rows. Set `deflate` to 1 through 9 for standard gzip
compression or 0 for uncompressed storage.

Explicit timestamps cost eight bytes per group row even for regular sampling.
This preserves jitter, clock resets and gaps without inferring a nominal
period. Channels sharing a clock share the same timestamp dataset.

## Reading with h5py

```python
import h5py

with h5py.File("run.h5", "r") as f:
    assert f.attrs["schema_version"] == 1
    group = f["groups/motor"]
    time_ns = group["time_ns"][:]
    signal = group["signals/current"]
    current = signal[:] * signal.attrs["scale"] + signal.attrs["offset"]
    print(time_ns, current, group.attrs["dropped_rows"])
```

MATLAB can read the same paths with `h5read` and attributes with `h5readatt`.
Inspect the hierarchy with `h5dump -H run.h5`.

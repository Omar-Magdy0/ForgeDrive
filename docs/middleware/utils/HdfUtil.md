# HDF5 signal recording

The [recorder API](@${fdBase}$@/fdlib/util/HdfUtil/HdfUtil.h) writes typed signal
batches to HDF5. For interactive recording and capture exports, see the
[RtPlot recording controls](RtPlotImGui.md#optional-hdf5-recording).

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

Each group has a preallocated column buffer. The timestamp ring publishes
the corresponding signal columns together. One `Append` can submit one row
or up to `batchRows` rows. A full queue rejects the complete submission.
The default capacity is `queueBatches * batchRows`, or 8,192 rows per group.
The default maximum submission and chunk size are both 1,024 rows.

Set `queueBytes` to use a shared storage budget instead of `queueBatches`.
Divide this budget by the sum of group row widths, including eight bytes
per timestamp. Each group receives that many physical rows, with one reserved
for ring bookkeeping. The usable capacity must cover at least one maximum
submission. This budget covers the column arrays, including the spare slots.
It excludes allocator overhead, stream descriptors and HDF5 caches.

For finite snapshots, set `synchronous` to write caller-owned columns
directly during Append. This mode allocates no queue and starts no worker.
Append can block on storage. Close flushes and finalizes the file.

The writer gathers contiguous rows without a second staging copy. It writes
full chunks or multiples of chunks when available and splits a wrap into
two contiguous writes. Set `writerRows` independently of the submission limit
to bound each drain (default 4096). Full drains prefer multiples of `chunkRows`.
Deflate uses byte shuffle before compression. A partial group becomes eligible
after `latencyMs` (default 50 ms) even
if other groups are idle. The worker checks idle queues every millisecond.
This is an accumulation deadline, subject to writer stalls. Set `flushMs` to
request periodic HDF5 flushes. Zero disables periodic flushes. Flush and close
drain partial chunks immediately. HDF5 calls are serialized
across recorders. Coordinate external HDF5 access separately when using a
non-thread-safe library.

`Stats()` exposes aggregate queued, peak, accepted, persisted and dropped rows,
per-group capacity and allocated column bytes. Submitted rows count accepted
and full submissions. Pending rows count accepted rows awaiting complete writes.
Divide persisted rows by batches for mean drain size. Maximum write time includes
waiting for the HDF5 lock. Throughput is the session average in rows per second. These counters are safe to
sample during acquisition and remain available after Close. A live sample
reads individual counters independently. Use the final snapshot for exact
accounting. Persisted means all columns were written through HDF5, with final
flush and close errors reported separately. Synchronize Open and Close with
all readers.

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

## Performance check

Build the optional `hdf_benchmark` target in a host Release build with
`FD_TEST_HDF=ON`. The arguments are rows per second, rows per submission,
duration in seconds, gzip level and a new destination path.

```sh
cmake --build fdlib/build/release --target hdf_benchmark
fdlib/build/release/hdf_benchmark 40000 1 30 0 run.h5
```

The benchmark generates 27 float64 channels and a shared timestamp. It paces
single-row calls in groups of 32 and uses a 32,768-row queue. Set `UNPACED=1`
for an overload run. Output fields in order are target rate, batch size, gzip
level, accepted rows, dropped rows, submitted rows/s, persisted rows/s through
close, sampled submission median and p99 in nanoseconds, file bytes, peak queued
rows, column buffer bytes and persisted rows. The latency sample is bounded
to 65,536 entries. Multiply persisted rows/s by 224 for raw bytes/s.

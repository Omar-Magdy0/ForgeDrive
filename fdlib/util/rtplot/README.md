# RtPlot

Add the `fdlib/util/rtplot` CMake subdirectory and link `rtplot` in a C++17 host
application. Include `util/rtplot/RtPlot.h`. One `Plot` owns one acquisition group.
Signal IDs are zero-based positions in immutable `Signals()` metadata.

```cpp
RtPlot::Plot group({{"Voltage", "V", 8192}, {"Current", "A", 8192}}, RtPlot::Delivery::Shared);
RtPlot::Settings settings;
settings.mode = RtPlot::Mode::Auto;
settings.level = 2.5;
settings.preUs = 50000;
settings.postUs = 50000;
group.Configure(settings);

// Producer, once per acquisition row
double values[] = {2.0, 0.3};
group.PushRow(1000, values, 2);

// Visualization worker, for example at 60 Hz
group.Publish();

// GUI, once per render pass
RtPlot::Frame frame; // Keep this object between passes.
group.TryTake(frame);
```

A frame contains one trace per signal and a common time window. A frontend can
overlay traces or distribute them across views, sharing horizontal limits when
desired and scaling each vertical axis independently. Use separate instances for
independent timebases or acquisition groups. Each has its own trigger, deadlines,
locks and publication slot. Schedule each independently. No resampling or clock
alignment is performed.

## Acquisition time

The consumer supplies a nonnegative microsecond timeline for each group.
`Push` and `PushRow` advance acquisition time to the newest input timestamp,
including skipped samples. A batch progresses one timestamp at a time.
Independent streams may arrive behind the group time. Their ordering is checked
per stream and they cannot move group time backwards.

Use `group.AdvanceTime(nowUs)` to report progress without a sample. It accepts
equal timestamps and rejects negative or backward values without mutation.
For an arbitrary time origin, call it before configuring the group or supply
the first sample. A paused source can stop advancing or repeat the same time.
To restart the timeline, call `Reset()` before supplying the new origin.

A real-time producer can convert a monotonic clock to microseconds. SIL uses
the motor model's simulation time. A device or playback producer can use its
own timestamps, advancing between samples when appropriate. All time values
within a group must share the same origin. Each group progresses independently.

`Update(frame)` and `Publish()` take no time arguments. Neither reads a clock
nor advances acquisition time. Host scheduling determines when frames are copied
and rendered. It cannot expire a timeout or change the accepted trigger sequence.

## Ingestion and timestamps

Use nonnegative microseconds on a common timeline within a group. The default
`Delivery::Independent` accepts individual samples or batches through `Push`.
Each enabled signal has its own capacity and progress. Set `Signal::enabled` to
false at construction to exclude a signal. Its trace stays empty and pushes fail.
`Delivery::Shared` requires equal capacities and enabled signals. `PushRow` takes
one value per signal in ID order and stores one timestamp and gap marker per row.
The row has one progress boundary. Frame samples keep their own timestamps for
compatibility with independent traces.

Construction requires at least one signal and positive capacities. Inputs are
borrowed only during the call. Invalid IDs, wrong delivery methods, null nonempty
inputs, incorrect row widths, nonfinite values, negative timestamps and backward
timestamps reject the entire call. Trigger source timestamps must leave room for
the configured post interval. Ordering is checked per independent signal or
shared row stream. Equal timestamps are accepted in arrival order. A forward
jump preserves history. Set `gapBefore` on the first sample or row after a known
gap to mark a segment boundary and prevent a trigger crossing that gap.

Call `Reset()` for a known clock restart. It clears this group’s histories,
pending capture, trigger arming, holdoff and unpublished frame. Caller-owned
frames remain valid. A completed Single remains held until `Configure`.

## Acquisition decimation

Set `Settings::decimation` or edit **Decimation (1:N)** under Trigger and click
**Apply / rearm**. The default is 1. Each independent stream or shared row group
stores its first sample and then every Nth input. A gap or reset restarts the
count. Changing N clears retained history and cancels the pending capture.
Allow the pre-trigger window to refill before relying on a complete capture.
A factor of zero is invalid.

Ordering, trigger detection and capture completion use every input timestamp.
A crossing can fall between stored samples. Decimation can omit short pulses
and alias high-frequency content. Use it for slow signals. Display reduction
runs separately on retained samples.

At 20 kHz, a factor of 5 stores 4 kHz (250 us per row). A 200000 us pre-trigger
and 800000 us post-trigger window needs at most 4001 rows, including endpoints.
Use a completion timeout longer than the post-trigger interval, for example
1500 ms of acquisition time. Simulation speed does not change this setting.

## Capture

`Configure` preserves history when decimation is unchanged, cancels pending work and rearms from subsequent
samples. Invalid source IDs, disabled trigger sources, negative durations,
overflowing window widths, nonpositive timeouts, nonfinite levels or invalid
hysteresis throw `std::invalid_argument`.

Rising arms strictly below the level at or below level minus hysteresis and fires
at or above the level. Falling reverses the comparisons. The crossing sample
supplies the trigger timestamp. Holdoff measures sample time since the last
accepted trigger. Detection runs during ingestion, including inside batches.

- Free ends at the newest stored timestamp in the group.
- Normal selects the first eligible crossing. The inclusive window spans
  `triggerUs - preUs` through `triggerUs + postUs`.
- Single captures once and holds. Ingestion continues.
- Auto follows Normal. Without a pending trigger, `timeout` allows a rolling
  view after the interval since configuration or the last completed capture.
  If time is unknown at configuration, the first time input starts the interval.
  Once eligible, the rolling view follows new data until the next trigger.

A capture completes when every enabled stream reaches or passes the end of
the window. Otherwise `completionTimeout` expires relative to trigger arrival.
Both timeouts default to 500 ms of acquisition time. Completion is measured
from the crossing timestamp. A sample at or beyond the deadline cannot extend
an expired capture. Time advancement alone can expire a pending capture but
cannot supply missing samples. `Frame::timedOut` indicates expiry and
`incomplete` lists signals missing the boundary or rows lost to capacity limits.

Normal and Auto rearm on acquisition completion. Crossings during an active
capture are ignored. A newer completed capture replaces the previous unread
one. One active, one unread and one being copied can coexist. Each history
reserves three additional capacities for capture data displaced by wraparound.
When a window exceeds capacity the earliest selected rows take priority.
Size histories for the full window and delivery skew.

## Visualization and ownership

Keep the group alive until all callers finish. Producers serialize writes.
A single visualization context chooses its cadence and uses either `Update(frame)`
for direct output or `Publish()` for a GUI handoff. Both return false while waiting,
held or when a rolling view has no changes. Ingestion never builds display frames.
Skipping updates leaves ingestion active. There is no internal scheduler or worker.

`Publish` replaces the single unread frame. `TryTake` attempts a short mutex lock
and swaps ownership on success. It returns false immediately on contention or
when no frame is available, leaving the previous frame intact. Use one GUI
consumer with exclusive ownership of its frame. Frames survive wraparound,
reconfiguration and reset. Reuse frame objects to retain vector capacity.

`Read` copies an inclusive time range from rolling history and throws
`std::out_of_range` for invalid IDs. Range selection uses binary search.
Copies and batch writes release the history lock between chunks of 128 samples.
A rolling view overtaken by wraparound may have a shortened trace listed in
`incomplete`. A concurrent `Read` can return a prefix. Allocation and resizing
of output vectors happen outside the history lock. Configuration and reset
serialize with producers and visualization work. Use `TryTake` for GUI access.
The host API provides no hard latency guarantee.

Run `python3 tools/fd.py test debug --filter rtplot` for host verification.

## Optional Dear ImGui frontend

Set `FD_RTPLOT_IMGUI=ON` before adding the module and link `rtplot_imgui`.
The default build only needs the core. The host supplies the repository's
Dear ImGui and ImPlot implementations, contexts, backend and frame lifecycle.
Use one `Scope` per group and keep its address stable for ImGui IDs.

```cpp
#include "util/rtplot/RtPlotImGui.h"

// Once, before starting acquisition. Group has at least two signals.
RtPlot::Scope scope(group, 2, settings);
scope.SetLayout(RtPlot::Layout::SideBySide);
auto channel = scope.GetChannel(1);
channel.panel = 0;
channel.axis = 1;
scope.SetChannel(1, channel);

// Visualization worker, at the chosen cadence
group.Publish();

// GUI thread, inside an ImGui window
scope.Draw({0, 400});
```

`Draw` uses the available width or height for zero dimensions. The size covers
the plot area below the controls. Each panel supports three independently
scaled Y axes. Channels default to round-robin assignment and can share an axis.
The Signals controls set visibility, color and placement. Legends display names
and units. Axis and panel indices are zero-based in the API.

Pause holds the displayed frame. Run resumes consuming snapshots. Live also
resumes following the newest frame end. ImPlot drag, wheel zoom and box selection
operate on the plot or individual axes. Horizontal navigation disables follow
for the affected time range. Vertical navigation leaves it enabled.

The horizontal axis shows elapsed time from the visible left edge. Its scale
stays fixed as live frames advance. The display chooses microseconds, milliseconds
or seconds from the window width. Start shows the absolute left edge in seconds
once for linked plots or above each independent plot. Numeric time controls and
the API use absolute microseconds.
`SetTime` selects absolute microsecond limits and disables follow.
`SetWindow` changes width while keeping the right edge fixed. Press Enter to
commit numeric time edits. Linked panels share the first panel's time and follow
state. Unlinking copies the current range to each panel. A gesture on a later
panel reaches previously drawn panels on the next render pass.

`Autoscale` requests a one-time fit of visible values. `ResetLimits` also restores
live follow and the configured capture width. Trigger edits are staged until
Apply / rearm. Construction and `SetTrigger` use `Plot::RequestConfigure`.
This validates immediately and queues the latest settings for the next
`Publish` or `Update`. The next acquisition operation or visualization pass applies them between batches.
When an acquisition owner resets its timebase, call `Scope::Clear()` on the GUI
thread to discard the displayed frame, restore live limits and request a Single
rearm if needed. This also clears a paused frame. The acquisition owner calls
`Plot::Reset()` separately.

The GUI uses only the short publication lock and holds no acquisition locks
during drawing. Keep scope state on the GUI thread. Use `Publish` even during
pause so acquisition and configuration continue.

`Reduce` selects the visible interval plus bracketing points, retaining the
first, minimum, maximum and last sample per pixel column in time order.
Gaps split buckets and produce NaN separators. Reduction is display-only.
The scope reuses the reduced trace until the snapshot, time range or pixel
width changes. The underlying frame and trigger detection retain full fidelity.

For headless GUI checks, configure a separate host build with
`-DFD_RTPLOT_IMGUI=ON`, build `rtplot_imgui_tests` and run
`ctest --test-dir <build> -R "Scopes |ImPlot " --no-tests=error --output-on-failure`.

## Optional HDF5 recording

Enable both frontend options before adding the module. Supply the normal ImGui
and ImPlot sources, an `etl::etl` target and the HDF5 C++ development package.
The module builds ImGuiFileDialog and links [HdfUtil](../../../docs/fdlib/HdfUtil.md).
If the application already defines `hdfUtil`, the module reuses that target.

```cmake
set(FD_RTPLOT_IMGUI ON)
set(FD_RTPLOT_HDF ON)
add_subdirectory(fdlib/util/rtplot)
target_link_libraries(my_app PRIVATE rtplot_imgui)
```

Use a persistent recording object and construct the scope with it. Keep the
plot alive longer than the recorder and the recorder alive longer than the
scope. Acquisition and publication use the same calls as before.

```cpp
RtPlot::Plot group({{"Voltage", "V", 8192}, {"Current", "A", 8192}}, RtPlot::Delivery::Shared);
RtPlot::Recording recording(group);
RtPlot::Scope scope(recording);
// GUI thread inside the usual ImGui window
scope.Draw();
// At application shutdown, before destroying group
if (!recording.Stop()) reportError(recording.Error());
```

Open **Recording** and enter a new path or use **Browse**. Select any enabled
channels. Visibility and selection are independent. **Start recording** fixes
the channel list for the session. **Stop recording** drains pending rows and
finalizes the file. The elapsed duration uses a steady host clock. File data
uses acquisition time. The controls show errors and rejected row counts.
Existing files are protected. Exports add a numeric suffix such as
`signals-1.h5` when the destination is occupied and display the saved path. The programmatic API can explicitly request overwrite.

Continuous recording taps accepted rows before acquisition decimation, trigger
evaluation and display reduction. Pause, zoom, a held trigger and publication
cadence have no effect. There is one raw consumer per plot. The callback runs
under the producer lock and must neither block nor reenter the plot. Recording
submits individual samples to HdfUtil. Its worker batches them into 1,024-row
chunks with 32,768 queued rows per timebase. Continuous files use uncompressed
storage for throughput. Capture exports use gzip level 3. A full queue rejects
the incoming row and marks
the next retained sample with a gap. Stop detaches the callback before draining.
Start, stop and export can wait for file operations on the control thread.

**Export window** takes the inclusive visible time interval from the current
snapshot. With unlinked axes choose the panel that defines the interval.
**Export trigger** uses the entire displayed trigger frame regardless of zoom.
These operations use retained samples before pixel reduction, including paused
frames. Acquisition decimation has already discarded skipped samples from the
frame. The export records its decimation factor. Use 1 for full-rate captures.
Continuous recording always receives every accepted sample.

### File layout

The HdfUtil v1 schema uses `/groups/shared` for a shared row or
`/groups/channel_<id>` for each selected independent stream. Each group has
`time_ns` (signed 64-bit microseconds multiplied by 1,000), `dropped_rows`
and `signals/gap_before` (uint8). Gaps indicate source discontinuities,
clock rewinds or rejected batches. `signals/signal_<id>` stores the original
float64 values and unit. Numeric IDs distinguish duplicate names and names
containing slashes. The `/metadata` attributes map `signal_<id>` to the
original name and identify continuous or capture mode. Capture metadata also
includes trigger time when present, timeout state and incomplete channels.

Leave `FD_RTPLOT_HDF` off for the original frontend. The core target never
links the recorder or ImGui. HdfUtil can be built independently.

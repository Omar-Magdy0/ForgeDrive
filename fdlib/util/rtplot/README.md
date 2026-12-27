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
shared row stream. Equal timestamps are retained in arrival order. A forward
jump preserves history. Set `gapBefore` on the first sample or row after a known
gap to mark a segment boundary and prevent a trigger crossing that gap.

Call `Reset()` for a known clock restart. It clears this group’s histories,
pending capture, trigger arming, holdoff and unpublished frame. Caller-owned
frames remain valid. A completed Single remains held until `Configure`.

## Capture

`Configure` preserves history, cancels pending work and rearms from subsequent
samples. Invalid source IDs, disabled trigger sources, negative durations,
overflowing window widths, nonpositive timeouts, nonfinite levels or invalid
hysteresis throw `std::invalid_argument`.

Rising arms strictly below the level at or below level minus hysteresis and fires
at or above the level. Falling reverses the comparisons. The crossing sample
supplies the trigger timestamp. Holdoff measures sample time since the last
published trigger. Detection runs during ingestion, including inside batches.

- Free ends at the newest timestamp in the group.
- Normal selects the first eligible crossing. The inclusive window spans
  `triggerUs - preUs` through `triggerUs + postUs`.
- Single captures once and holds. Ingestion continues.
- Auto follows Normal. Without a pending trigger, `timeout` allows a rolling
  update after the interval since configuration or the last update.

A capture completes when every enabled stream reaches or passes the end of
the window. Otherwise `completionTimeout` expires relative to trigger arrival.
Both timeouts default to 500 ms. Use the same steady clock for ingestion and
visualization calls. A batch has one arrival time. Polling `Update` or `Publish`
checks deadlines even when acquisition stops. Samples arriving at or after the
completion deadline cannot extend a timed-out capture. `Frame::timedOut` indicates
expiry and `incomplete` lists signal IDs that missed the boundary or lost rows
to capacity limits. A gap is represented by its sample marker.

Only one capture is retained. Further crossings are ignored until the capture
is consumed by `Update` or `Publish`. Each rolling history reserves another
capacity of storage for capture rows displaced by wraparound. This protects
available pre-trigger data without copying the window at trigger time. If the
window exceeds capacity, the earliest selected rows take priority. Size histories
for the full window and any delivery skew. Data already overwritten before the
trigger cannot be recovered.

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
`SetTime` selects absolute microsecond limits and disables follow.
`SetWindow` changes width while keeping the right edge fixed. Press Enter to
commit numeric time edits. Linked panels share the first panel's time and follow
state. Unlinking copies the current range to each panel. A gesture on a later
panel reaches previously drawn panels on the next render pass.

`Autoscale` requests a one-time fit of visible values. `ResetLimits` also restores
live follow and the configured capture width. Trigger edits are staged until
Apply / rearm. Construction and `SetTrigger` use `Plot::RequestConfigure`.
This validates immediately and queues the latest settings for the next
`Publish` or `Update`. The worker applies them before producing a frame.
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

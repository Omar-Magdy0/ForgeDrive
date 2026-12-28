# RtPlot with Dear ImGui

The [Scope API](@${fdBase}$@/fdlib/util/rtplot/RtPlotImGui.h) displays frames from
a [RtPlot acquisition group](RtPlot.md). The application owns the producer and
the visualization worker. The frontend owns layout, navigation and signal selection.

## Integration

Set `FD_RTPLOT_IMGUI=ON` before adding the module and link `rtplot_imgui`.
The frontend builds with C++23 and uses the vendored Glaze headers privately.
The core remains C++17. The host supplies the repository's
Dear ImGui and ImPlot implementations, contexts, backend and frame lifecycle.
Use one `Scope` per group and keep its address stable for ImGui IDs.

```cpp
#include "util/rtplot/RtPlotImGui.h"

// Once, before starting acquisition. Group has at least two signals.
RtPlot::Scope scope(group, 2, settings);
const auto column = scope.AddColumn();
scope.MovePlot(1, column, 0);
scope.SetTitle(1, "Current");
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
**Layout**, **Signals**, **Trigger** and **Recording** (when available) open
scrollable popups without resizing the plots. Click outside or press Escape
to close a popup. Recording status and Stop recording stay visible.

The Signals controls set visibility, color and placement. Legends display names
and units. Axis indices are zero-based. Channel assignments use stable plot IDs.

## Live and held navigation

The live right edge tracks the latest sample timestamp in the published frame.
Use the mouse wheel over a plot or its time axis to zoom. **Span** sets
the visible duration on Enter. Span and trigger timing fields display up to five significant digits
in seconds, milliseconds or microseconds. Enter a value with a unit such as `1 s`, `250 ms` or
`50 us`. Bare numbers in timing fields are seconds, so `1.5` and `1.5 s` both mean
one and a half seconds. Trigger windows and holdoff require whole microseconds, and
timeouts require whole milliseconds. Level and hysteresis also accept engineering prefixes
such as `1.5k` and `2.5m`. Hover over a field to see its exact value. **+** halves it and **−** doubles it. The
programmatic equivalent is `SetSpan(plotId, durationUs)`. Horizontal dragging has no effect
on a live view. Select Pause to hold the current frame, then drag horizontally to inspect
retained history. Select Run to resume. Drag or zoom on a vertical axis to change its scale
independently. The visible duration does not determine acquisition history capacity.

Start shows the acquisition origin in seconds. It stays fixed until a clock
reset. Rolling plots measure elapsed time from that origin. The left edge can be
negative until the acquisition has filled the visible duration. Zooming changes the
duration while keeping the right edge at the latest timestamp.

Triggered plots use the crossing as zero. Pre-trigger times are negative and
post-trigger times are positive. The toolbar shows the absolute acquisition
trigger timestamp beside the start time. For example, a 10 ms pre-trigger and 40 ms
post-trigger capture spans −10 to +40 ms, even as successive triggers arrive
at different absolute times. Panning and zooming preserve the trigger origin.
Subsequent captures retain the zoom and offset relative to the new trigger.
Changing the span recenters the view on the trigger or the end of paused history.
The visible span is limited to the captured interval. Use Reset limits to
fit the full capture.
Run resumes consuming frames and restores the live anchor for rolling views.

**Link time axes** shares the first plot's duration and held viewport across
plots. Each stacked column aligns the plotting areas and shows time ticks and
the axis label only on its bottom plot. Unlinked plots have individual controls
and axes.
Unlinking preserves each current view. A gesture on a later linked plot reaches
previously drawn plots on the next render pass. `VisibleRange(id)` reports the
current bounds in acquisition microseconds for export. There is no editable
absolute time range or follow setting.

`Autoscale` fits visible values once. `ResetLimits` restores the configured
capture width for live views and fits the full interval for held views.
Trigger edits take effect on Apply / rearm. Construction and `SetTrigger`
queue settings with `Plot::RequestConfigure`. The next acquisition operation
or visualization pass applies the most recent request between batches.

## Layout and persistence

The default is one column with vertically stacked plots. Open Layout to add
columns or plots, edit titles, change relative widths and heights, or move
plots with Up, Down, Left and Right. Removing a column moves its plots to a
neighbor. Removing a plot redirects its signals to the first remaining plot.
The last plot and column are protected.

Save Layout and Load Layout use a JSON path on the GUI thread. The corresponding
API returns a boolean and exposes errors through `LayoutError()`. A failed
load preserves the current workspace. A layout-only load leaves capture and
recording active. Changed trigger settings rearm acquisition. Changing decimation
also clears retained history.

Version 1 stores these fields.

| Field | Contents |
|---|---|
| `version`, `linked` | Schema version and shared time-axis preference |
| `columns` | Ordered IDs, relative widths and ordered `plots` |
| `plots` | IDs, titles, relative heights, preferred `durationUs`, vertical ranges and fit flags |
| `signals` | Stable keys, assigned plot IDs, zero-based axes, visibility and RGBA colors |
| `trigger` | Source key, mode, edge, level, hysteresis, pre/post windows, holdoff, both timeouts and decimation |

Mode values are Free 0, Auto 1, Normal 2 and Single 3. Edge values are Rising 0
and Falling 1. Trigger durations use microseconds, except `timeoutMs` and
`completionTimeoutMs`. The layout excludes samples, absolute time limits,
held frames, recording sessions and transient GUI state.

Provide a unique `Signal::key` when names can change or repeat. Otherwise the
signal name serves as its key. Missing assignments are retained on resave.
A missing trigger source temporarily selects Free mode. Reload the saved
layout against a registry containing the missing signals to restore them.

## Display ownership

When an acquisition owner resets its timebase, call `Scope::Clear()` on the GUI
thread to discard the displayed frame, restore live limits and request a Single
rearm if needed. This also clears a paused frame. The acquisition owner calls
`Plot::Reset()` separately.

The GUI takes published frames without waiting for acquisition. Drawing uses
the caller-owned snapshot. Keep scope state on the GUI thread. Use `Publish` even during
pause so acquisition and configuration continue.

`Reduce` selects the visible interval plus bracketing points, retaining the
first, minimum, maximum and last sample per pixel column in time order.
Gaps split buckets and produce NaN separators. Reduction is display-only.
The scope reuses the reduced trace until the snapshot, time range or pixel
width changes. The frame retains the samples selected by acquisition decimation. Trigger
detection uses every input sample.

## Verification

For [headless GUI checks](@${fdBase}$@/fdlib/test/util/test_rtplot_imgui.cpp), configure a separate host build with
`-DFD_RTPLOT_IMGUI=ON`, build `rtplot_imgui_tests` and run
`ctest --test-dir <build> -R "Scopes |ImPlot " --no-tests=error --output-on-failure`.

## Optional HDF5 recording

Enable both frontend options before adding the module. Supply the normal ImGui
and ImPlot sources, an `etl::etl` target and the HDF5 C++ development package.
The module builds ImGuiFileDialog and links [HdfUtil](HdfUtil.md).
If the application already defines `hdfUtil`, the module reuses that target.

```cmake
set(FD_RTPLOT_IMGUI ON)
set(FD_RTPLOT_HDF ON)
add_subdirectory(fdlib/util/rtplot)
target_link_libraries(my_app PRIVATE rtplot_imgui)
```

Construct the scope with a persistent [Recording object](@${fdBase}$@/fdlib/util/rtplot/RtPlotRecording.h). Keep the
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
chunks. The popup defaults to a 64 MiB queue budget. Each shared row uses
eight bytes per selected signal plus nine for time and gap. Independent
signals each use 17 bytes per row. Each timebase reserves one extra slot.
Stop detaches the producer and finalizes asynchronously. Poll reports the
result and updates the final statistics. Explicit Stop waits for completion. Continuous files use uncompressed
storage for throughput. Capture exports use gzip level 3.
Export traverses the frame once, converting up to 1024 rows at a time into
reusable columns. It writes directly without a recording queue or worker. A full queue rejects
the incoming row and marks the next retained sample with a gap. Stop detaches the callback before draining.
Start and export can wait for file operations on the control thread.

**Export window** takes the inclusive visible time interval from the current
snapshot. With unlinked axes choose the plot that defines the interval.
While running, export takes the available rows of an in-progress trigger
without waiting for post-trigger completion or consuming the capture.
Unfinished channels are marked incomplete. Otherwise **Export trigger**
uses the displayed trigger frame regardless of zoom.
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

# RtPlot with Dear ImGui

The [Scope API](@${fdBase}$@/fdlib/util/rtplot/RtPlotImGui.h) displays frames from
a [RtPlot acquisition group](RtPlot.md). The application owns the producer and
the visualization worker. The frontend owns layout, navigation and signal selection.

## Integration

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
The request validates settings immediately. The next acquisition operation or
visualization pass applies the most recent request between batches.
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
chunks with 32,768 queued rows per timebase. Continuous files use uncompressed
storage for throughput. Capture exports use gzip level 3. A full queue rejects
the incoming row and marks the next retained sample with a gap. Stop detaches the callback before draining.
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

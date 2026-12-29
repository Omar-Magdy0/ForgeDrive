# DaqTool

[DaqTool](@${fdBase}$@/ForgeTool/DaqTool.h) accepts a validated registry and complete DAQ payloads. A headless caller feeds descriptors to the registry, calls Configure once, then feeds Receive from one producer. Call Lost on framing loss. A single controller owns selection and recording transitions. Poll UpdateRecording until Busy clears after Start or Stop. UpdatePlot is optional and has one consumer. Stop the producer before destroying the tool.

## Device session

The [FDMC binding](@${fdBase}$@/ForgeTool/Fdmc/Fdmc.cpp) borrows the connection and supplies RPC transport and conversion to [DaqTool::Session](@${fdBase}$@/ForgeTool/DaqToolSession.h). The session manages [discovery](FdrpcTool.md#daq-discovery). The GUI thread publishes a completed registry to the receiver before requesting fresh Sync frames. The receiver reads TCP or USB, parses ABF and routes codec payloads directly to the decoder. The RPC reply ring holds 31 frames. Overflow cancels the outstanding call. Closing detaches the DAQ callbacks and cancels outstanding discovery. Reopening starts fresh DAQ discovery on the existing RPC connection. Refresh replaces the registry when RPC and recording are idle. Use it after a device configuration change that alters descriptors.

The receiver converts each completed batch once. Signed integer fractions use divisors 2¹⁵ and 2³¹. Unsigned fractions use 2¹⁶ and 2³². Float32 uses its decoded IEEE value. Apply scale and offset to the normalized value. FDMC masks phase bits for PWM ETheta and XMC Theta. The Omega descriptor includes the Q15 correction for its 32-bit container. Other applications can supply their own conversion function.

## Time and loss

Each stream starts at zero on its first Sync. The decoder supplies the next counter and rate. Compute elapsed nanoseconds from the segment tick count with integer division. A rate change starts a new segment at the previous segment's end. Forward counter differences below half the unsigned range advance time and count missing ticks, including across wrap. Larger differences start a new segment and mark a discontinuity. A reset that resembles forward movement is ambiguous. A framing or decoding failure marks the next recovered batch. Open a new session after reconnecting.

The protocol carries no shared epoch. Compare intervals within a stream. Cross-stream alignment is approximate. Plot time uses integer microseconds. Recording uses nanoseconds. No rows are synthesized.

## Recording and display

Start opens an exclusive file asynchronously. The first accepted batch follows successful opening. Stop disables appends under the same short mutex used for batch submission, then closes and drains asynchronously. Session destruction waits for pending work and finalizes the recorder. Select channels before opening. Each selected stream has its own group under /groups, with time_ns and signal datasets under signals. Float columns carry physical units. Counter, rate and gap columns preserve timing evidence. Original descriptors are in /metadata. A full queue drops the incoming batch and increments dropped rows. Check persisted rows and errors after closing.

Open **Recording** to choose the HDF5 path, signals and buffer duration.
The line below the recording button shows elapsed time and written rows during recording. Hover over the information icon for acquisition counters, exact row counts, queue peak and throughput. Expand a stream to see its rate and channels, then expand a channel to inspect its metadata.
The GUI defaults to 30 seconds of buffering. It rounds the fastest selected
stream's observed rate up to whole blocks of 1024 rows per group, with a
minimum of eight blocks and a maximum of 1024. Before rates arrive the
minimum applies. The estimate includes one reserved slot per group and
17 bytes of timing and gap data plus four bytes per selected channel per
row. The uncompressed throughput estimate uses each stream's own rate.
The queue size is fixed at Start. During finalization the display shows
the snapshot taken at Stop until the final result is available.

The receiver submits to HdfUtil before offering the batch to the display ring. Its default capacity is 256 batches. A full ring drops the display copy and marks the next displayed batch. A separate worker pushes independent traces to one rtplot group per stream and publishes frames. Each [scope](../middleware/utils/RtPlotImGui.md) controls visibility, trigger, acquisition decimation and its own saved layout. Live zoom preserves the latest timestamp. Pause holds the displayed frame. Capture export uses rtplot's HDF integration and can take time on the control thread. The scope's continuous recording button is disabled.

## Automation

Use the [MCP](Mcp.md) tool daq with the connection ID. Status reports discovery, recording transitions, queue high water, accepted, persisted and dropped rows. Signals pages through metadata and per-stream diagnostics. Refresh restarts discovery. Select takes stream, channel and enabled as 0 or 1. Start takes path, optional batches for the writer queue, deflate level 0–9 and a signals list of stream and channel pairs. Pass the returned recordingId to stop the same recording. Poll status after start and stop. MCP export writes a snapshot on a worker. Poll exporting and exportError for completion. Configure mode 3 for a single capture with edge, level, hysteresis, preUs and postUs. The capture action reports the stream state. The completed single capture remains available after display until reconfiguration.

Use `daq` with `layout/save` or `layout/load` to save or restore one stream’s [scope layout](../middleware/utils/RtPlotImGui.md#layout-and-persistence). Supply the connection ID, zero-based stream index and JSON path. Relative paths resolve from ForgeTool’s working directory. Saving overwrites the destination. Loading applies the saved trigger settings and may rearm acquisition or clear retained history if decimation changes.

```json
{"action":"layout/save","id":"tcp:127.0.0.1:5001","stream":0,"path":"pwm.json"}
```

Both actions return the path in `id` and a status of `saved` or `loaded`. A failed load returns the scope error and preserves the current layout.


Configure takes stream, channel and optional enabled, decimation, preUs, postUs and mode. Modes 0 through 3 select free, auto, normal and single acquisition. Recent returns up to 128 retained plot samples for a stream and channel, defaulting to 16. Display history can omit samples. Export takes a stream and path and uses the current plot acquisition with the recording selection. Use continuous recording for complete acquisition windows.

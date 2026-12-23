# Dvp protocol and API

One connection carries a single procedure. The [lifecycle decision](adr/Lifecycle.md) explains the synchronization point. See the [run guide](index.md) for transports and results.

## Wire format

Use printable ASCII (0x20–0x7E), followed by one LF (0x0A). The complete frame is 2–64 bytes including LF. CR, NUL and blank lines are invalid. Keywords are case sensitive. Separate fields with one space. A token is one or more non-space printable characters. Text starts with a non-space character and consumes the remainder of the line. A decimal matches `-?[0-9]+(\.[0-9]+)?`. Brackets below denote an optional field.

| Direction | Frame | Contract |
|---|---|---|
| PC → DUT | `START` | Only in idle after reset or process launch. |
| DUT → PC | `BEGIN code` | One procedure code token. |
| DUT → PC | `CASE text` | Name of the next stable observation state. |
| DUT → PC | `EXPECT text` | Qualitative acceptance statement. |
| DUT → PC | `RANGE name low high unit [sample]` | Name and unit are tokens. Bounds and optional reading are decimals in that unit. Require low ≤ high. |
| DUT → PC | `READY` | Ends a batch of 1–64 expectations. Hold the state until a command or local failure. |
| PC → DUT | `STEP` | Advance once after evaluating the entire batch. |
| PC → DUT | `ABORT` | Request cleanup at the active wait point. |
| DUT → PC | `END` | Successful execution after the last STEP and cleanup. |
| DUT → PC | `ABORTED` | Terminal acknowledgment after abort cleanup. |
| DUT → PC | `ERROR text` | Terminal execution, framing or command error when transmission is possible. |

Example with a supplied reading and a qualitative observation in one case. Arrows indicate direction and are outside the frame.

```text
→ START
← BEGIN EXAMPLE
← CASE Running
← RANGE Periods 195 205 count 200
← EXPECT Indicator steady
← READY
→ STEP
← END
```

The PC compares decimals inclusively. Without a sample it prompts for a measurement. Qualitative responses are `y` or `n`. Enter `s` to skip or `q` to abort. A failed check permits advancement. Measurements and decisions remain on the PC. [run](@${fdBase}$@/Dvp/verify.py) also accepts an observation function returning the same strings.

## Recovery

Send only at the specified turn. Commands carry no sequence number. Never pipeline or retry STEP. The receiver interprets bytes at its next read, so queued premature commands cannot be distinguished from valid ones. A malformed or oversized line is consumed through LF or a transport failure, then terminates the run. Receivers retain partial frames and leave subsequent bytes for later reads. Writers resume only the unsent suffix.

On an operator abort at READY, wait for ABORTED. On a reset, timeout, malformed response or disconnection, preserve partial results, attempt ABORT if the session might still be active and close. An unconfirmed abort provides no evidence of cleanup. After a terminal frame, restart the process or reset the device. Never resume a partial run.

## Implementation boundaries

| Entry point | Responsibility |
|---|---|
| [Dvp::Run](@${fdBase}$@/Dvp/Dvp.h) | Implement once per executable. Own initialization, ordered operations and cleanup. Return Next for completion, Abort for a confirmed request or Error for failure. |
| [Dvp::Send, Sample](@${fdBase}$@/Dvp/Dvp.cpp) | Pass a valid NUL-terminated frame body without LF. Sample appends an unsigned reading to a RANGE body. Check false for invalid length, character or transmission failure. |
| [Dvp::WaitNext](@${fdBase}$@/Dvp/Dvp.cpp) | Send READY and block for one command. Propagate Abort or Error through cleanup before returning to main. |
| [Dvp::Transport::Init, Read, Write](@${fdBase}$@/Dvp/Transport/Select.cmake) | The build selects a concrete type. Initialize once after platform and driver setup. Read blocks for one byte and returns false on failure. Write borrows storage until return and reports bytes consumed, zero on failure. |
| [Python transports](@${fdBase}$@/Dvp/verify.py) | Implement `read(size, timeout)`, `write(data)` and `close()`. Return up to size bytes, empty on timeout or disconnect. Raise OSError for failures. The default PC frame deadline is 5 seconds, configurable with `--timeout`. |

Use a single foreground caller. Keep transport calls out of callbacks. Framing owns fixed 64-byte buffers and hands a complete line including LF to the transport. A transport may consume a prefix.

### Generated driver adapter

[DriverTransport](@${fdBase}$@/Dvp/Transport/Driver.h) binds a driver type at compile time. [The USB binding](@${fdBase}$@/Dvp/Transport/Usb.h) selects `Fd::Link` and `FdDrv_TickMs` for both Host and embedded builds. The adapter owns exclusive foreground access to the stream.

- Init calls the driver’s Init and records the empty TX queue capacity. The driver must expose stable free capacity through WriteAvailable.
- Read services Update and polls Connected and Read with interrupts enabled. Initial input has no deadline. An active command fails on a reported disconnect or after 120 seconds of driver time since the last completed transmit. Host procedures using [externally advanced SilTick](../fdlib/driver/Host/Host.md#drv) pause this deadline while waiting for input. PC frame timeouts use wall time.
- Write polls Update and WriteAvailable, submits a bounded chunk, calls Flush and services Update until capacity is restored. This also drains the terminal frame. The one-second deadline per write depends on a progressing driver tick and nonblocking driver operations. The Host socket can block during a write and can retain stale connection state. Restored capacity establishes local completion only.
- A future driver with different completion semantics needs an adapter implementing the same Init, Read and Write interface. Keep peripheral setup in its generated driver. See the [wrapper tests](@${fdBase}$@/Dvp/Transport/Test.cpp).

After a link error, reset the DUT before reconnecting. The underlying [Usbxch queue](../fdlib/driver/Usbxch.md#reset-and-recovery) can retain unconfirmed bytes.

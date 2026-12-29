# Dvp ASCII protocol

Send one ASCII command per line over the selected byte stream. [Dvp.h](@${fdBase}$@/Dvp/Dvp.h) declares the command numbers, argument accessors and reporting API. [Dvp.cpp](@${fdBase}$@/Dvp/Dvp.cpp) implements framing and dispatch.

## Commands

Start each line with uppercase `G` immediately followed by an unsigned decimal command number. Terminate with LF. The receiver ignores CR, so CRLF also works. Send one command at a time.

| Command | Effect | Response |
|---|---|---|
| `G0` | Abort, call `PcdDeinit()` and return to index zero | `ABORTED` |
| `G1` | Advance one index | `T<index> <name>` followed by the test exchange, or `END` at the terminal index |
| `G2` | Read the current index, including zero when idle | `T<index>` without a name |
| `G3` | Stop, initialize the procedure and start a new session at index zero | `N<count> <procedure>` |
| `G4` | Ping | `PONG` |
| `G5` | Apply optional procedure-defined stimuli | `T<index>` on success, otherwise `ERR <message>` |

Initialize each desktop session with `G3`. The firmware also initializes local procedure state at boot, when a client may be absent. It sends the count and procedure identifier in response to `G3` and has no unsolicited startup banner. The count is the positive decimal number of tests, excluding the terminal index. Gpio returns `N2 Gpio`, Hall returns `N2 Hall`, Encoder returns `N3 Encoder`, Adc returns `N2 Adc`, Timer returns `N7 Timer` and Mc3p returns `N25 Mc3p`. The identifier is one nonempty printable ASCII token with no spaces. Keep the entire reply within 64 bytes including LF. DvpBench rejects count-only replies such as `N1` before sending the first step. The firmware accepts `G1` from idle, but a client needs the count to establish completeness.

The receiver retains partial lines across polls and dispatches at most one line per foreground pass. It counts up to 63 bytes before LF after discarding CR. Empty lines are ignored. A malformed nonempty line, embedded NUL, command number outside the unsigned range or overflow produces `ERR Invalid command`. After overflow, input resumes after the next LF. Common commands with valid arguments produce `ERR Unexpected arguments`. Other numbers go to `PcdCommand`. For unsupported numbers both procedures reply `ERR Unknown command`. Rejection leaves the index unchanged.

### Optional stimulus injection

`G5 A120` supplies one input. `G5 A120 B200` supplies two in one update. Each uppercase letter identifies a procedure-defined input and immediately precedes its value. Use the existing [numeric formats](#arguments-and-values). The procedure defines the supported letters, types, units, ranges and timing.

The common parser passes the complete argument list to `PcdCommand(5)`. A supporting procedure validates every argument before applying any change. Reject empty updates, unknown or duplicate letters, malformed values and out-of-range inputs. Commit the validated values together and synchronize with concurrent readers where needed. Success returns the current index without advancing. On rejection, preserve all inputs and procedure state. Framing and token errors return `ERR Invalid command`.

Procedures without stimulus support use their existing unknown-command path. Adc, Timer and STM32 Mc3p return `ERR Unknown command` for well-formed `G5` commands. A future DvpBench client will forward the command without interpreting its arguments.

### Host Mc3p inputs

After reset, send a command such as `G5 B2048 A2304 C1920` to change the raw ADC inputs. The reply gives the current index, for example `T0`. Each key accepts a decimal count from 0 through 4095 in the default configuration.

| Key | B | U | V | W | A | C | T | P |
|---|---|---|---|---|---|---|---|---|
| Input | Bus voltage | U voltage | V voltage | W voltage | U current | W current | Temperature | Potentiometer |
| Default | 2048 | 512 | 1024 | 1536 | 2304 | 1920 | 1000 | 3000 |

Omitted inputs retain their values. Empty updates, duplicate keys, unknown keys and invalid counts return `ERR Invalid sample` without changing the inputs. Reset restores defaults. The procedure compares against the default fixture, so custom samples can produce failed comparisons. Send updates between steps when inspecting the raw reports.

## Reports

The [test progression decision](adr/Progression.md) explains why the transition itself confirms a step.

After `G3` returns `N7 Timer` on [Timer](index.md#what-each-procedure-verifies), send `G1` followed by LF. A completed measurement returns five lines.

```text
T1 TimerPeriod
E1 frequency_hz 2000 T100
EEND 1
R1 2000
REND 1
```

This Host Mc3p example shows the first step of a separate run. The readings and serialized float values are examples.

```text
T1 VoltageScale
E1 gain 1e0 T3e-4
E2 offset 5e-1 T5000001e-10
EEND 2
R1 999867e-6
R2 5003174e-7
REND 2
```

The named test announcement confirms advancement. The test name occupies the rest of the announcement. Expectation names are single tokens. Use one ASCII space between fields. Values may contain spaces. There is no quoting or escaping. Keep CR and LF out of names and values. The firmware writes strings verbatim.

| Firmware call | Wire effect |
|---|---|
| `TEST(name)` | Emits `T<test> <name>` on entry and returns true once. At zero or on repeated calls for the same index it returns false and emits nothing. |
| `EXPECTED(name, value)` | Emits `E<index> <name> <value>` and returns that index as `uint32_t`. Numbering starts at one on each test entry. |
| `EXPECTED(name, value, tolerance)` | Appends ` T<tolerance>` to the numeric expectation. |
| `EEND()` | Emits `EEND N` once with the number of declarations. |
| `REPORT(index, observed)` | Emits `R<index> <observed>` without changing numbering. |
| `REND()` | Emits `REND N` with the number of DUT reports. |
| `ERR(message)` | Emits `ERR <message>` without changing the test index. |
| `END()` | Stops the procedure, then emits `END`. |

A normal test exchange has the order `T`, zero or more `E` lines, `EEND`, zero or more `R` lines, then `REND`. Declare all expectations on entry. The first report, `REND()` or the end of the first foreground pass closes declarations if the procedure has not already called `EEND()`. Repeated closure emits nothing. A later `EXPECTED()` returns zero and emits nothing. An empty test sends `T<index> <name>`, `EEND 0` and `REND 0`.

Both counts are unsigned decimal totals for the current test. `EEND` uses the last allocated expectation index. `REND` counts serialized report lines regardless of index or order. Skipped nonfinite values contribute nothing. For example, a test with three expectations and only `R3 42` from the DUT sends `EEND 3` and `REND 1`. The desktop can then collect the two outstanding observations externally.

`EEND` establishes the complete set of expectations. Reports may arrive later, including on subsequent foreground passes. `REND` closes DUT reporting even when all observations come from outside the DUT. The procedure sends it once on normal completion. An execution error or interruption may cut the exchange short. The client must reject out-of-order messages.

The `T` at the start of a line identifies a test or status reply. The `T` after a numeric value introduces a tolerance. A status reply has no name.

A numeric expectation can end with an optional ` T<tolerance>` field. For example, `EXPECTED("gain", 1.0f, 0.0003f)` emits `E1 gain 1e0 T3e-4` at index one. The PC accepts values from 0.9997 through 1.0003 inclusive. The tolerance is an absolute distance in the same units as the value. Its sign is ignored. Omission means exact numeric equality.

Integer expectations accept signed or unsigned 32-bit tolerances without rounding. `EXPECTED("count", 10, 2)` emits `E1 count 10 T2` at index one and accepts 8 through 12. Use a float tolerance for fractional distances. A float expectation takes a float tolerance. Nonfinite tolerances return zero without allocating an index.

The third argument of `EXPECTED("value", 12, -3)` now specifies tolerance, giving 12 ± 3. For the former mantissa and exponent meaning, use `EXPECTED("value", 0.012f)` or `REPORT(idx, 0.012f)`.

Reports can arrive in any order after their declarations. The firmware does not validate report indices or prevent duplicates. Both APIs accept strings, signed and unsigned 32-bit integers, and floats. Nonfinite floats produce no line. A skipped expectation returns zero. A zero index is invalid for a report.

Integers use decimal digits. Float zero is `0`. For other finite floats the writer scales the magnitude into the range from 1,000,000 inclusive to 10,000,000 exclusive using float arithmetic, rounds to an integer and removes trailing zeros while adjusting the exponent. It writes the signed mantissa, lowercase `e` and signed decimal exponent, including `e0`. The transmitted values and tolerances define the comparison. DvpBench uses decimal arithmetic without extra tolerance. Scaling and rounding can change the last digit. For example, the Host build emitted `T5000001e-10` for `0.0005f`, which gives an absolute limit of 0.0005000001. The wire syntax also permits `T5e-4`, which means exactly 0.0005.

## Completeness and recovery

- DvpBench is responsible for preventing premature advancement. Check each named index in sequence from one through the announced count. Compare each completion count with the number of corresponding lines received. Treat a mismatch as an incomplete exchange before requesting external observations. Reject unknown, duplicate or zero report indices.
- Wait for `REND` before requesting missing values from an external provider. Send the next `G1` only after comparing every required observation and recording the results. For an empty test, wait for both markers. Neither elapsed time nor a status reply establishes readiness.
- If the operator explicitly requests early advancement, record the unfinished test as incomplete before sending `G1`. The DUT advances on receipt and can interrupt a pending measurement.
- The step after the last test returns `END` alone and restores index zero. `END` means normal termination. Execution completeness requires every announced index and its completed exchange. Verification success additionally requires all required observations and passing comparisons. An empty test has no comparisons. A failed comparison can coexist with complete execution.
- `ABORTED` confirms cleanup after `G0`. A reset during execution interrupts the previous run and returns the new count. An `ERR` during a test leaves its index observable. A timeout, disconnect, unexpected transition or partial response leaves the run incomplete. Preserve partial results separately from the new run.
- Restart on a clean stream with `G3` and wait for the count before issuing `G1`. Never retry an uncertain step or resume from a status reply. Disconnect alone neither stops the procedure nor clears a partial command. If a partial line may remain, discard stale replies and re-establish framing before reset. A clean connection alone does not guarantee a clean parser. A partial command can absorb the first reset request. On rejection, send a fresh reset on the next line and require a valid count.
- The firmware limits incoming commands but does not cap outgoing strings. [DvpBench](../DvpBench/index.md) accepts at most 64 bytes per reply including LF and any CR. It rejects incomplete lines, non-ASCII bytes, unexpected test indices, early termination and invalid observation indices. It has no total step size limit.
- The PC interprets values by syntax. Signed decimal integers with optional `e` or `E` and signed decimal exponent use decimal comparison. A leading `>=` selects an inclusive lower bound, as in Mc3p's sync expectation. Other text uses exact equality. Numeric-looking strings have numeric semantics. Decimal points are invalid for numeric observations. A numeric token followed by a space requires a single valid `T` field.

## Arguments and values

The common commands take no arguments. Procedure commands may take up to 16 whitespace-separated tokens after the command number. An initial uppercase letter selects a parameter and must have a value in the same token. Other tokens have the NUL character as their key. There is no quoting. A missing value or excess tokens rejects the command.

`GetInt32`, `GetUint32`, `GetFloat` and `GetString` select the first matching key and use the caller's default for missing or invalid values. Strings point into the receive buffer. Copy any data needed beyond dispatch. Numeric arguments use decimal integers. Floats use a signed 32-bit integer mantissa with an optional `e` or `E` exponent from −38 to 38. For example, `5e-1` represents 0.5. Decimal points are rejected. These exponent bounds apply to incoming command arguments. The reply grammar has no corresponding explicit exponent bound.

## Transport and timeouts

See the [transport decision](adr/Transport.md) for the boundary between the selected backend and the shared parser and transfer helpers.

`Io_WriteBlk` and `Io_ReadBlk` return the number of bytes transferred. `Io_ReadUntil` includes the delimiter in that count and leaves following bytes for the next read. It adds no string terminator. A short count can indicate a timeout. Check the last received byte to distinguish a delimiter from a partial line.

Each call uses elapsed [driver milliseconds](../fdlib/driver/Drv.md#millisecond-clock) and attempts I/O once even with a zero timeout. A timeout cannot interrupt a blocking backend call. Reporting allows 100 ms per write fragment and does not propagate a short count. A stalled transport can therefore leave an incomplete line. Use a client deadline and treat incomplete results as unknown.

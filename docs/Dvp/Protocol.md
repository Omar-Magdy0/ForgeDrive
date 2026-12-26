# Dvp ASCII protocol

Send one ASCII command per line over the selected byte stream. [Dvp.h](@${fdBase}$@/Dvp/Dvp.h) declares the command numbers, argument accessors and reporting API. [Dvp.cpp](@${fdBase}$@/Dvp/Dvp.cpp) implements framing and dispatch.

## Commands

Start each line with uppercase `G` immediately followed by an unsigned decimal command number. Terminate with LF. The receiver ignores CR, so CRLF also works.

| Command | Effect | Response |
|---|---|---|
| `G0` | Abort and return to index zero without reinitializing the procedure | `OK` |
| `G1` | Increment the test index | `OK`, followed by the step report or `END` |
| `G2` | Read the current index | `T<index>` then `OK` |
| `G3` | Return to zero and call `PcdInit()` | `OK` |
| `G4` | Ping | `OK` |

Other numbers go to `PcdCommand`. Both current procedures reply `ERR Unknown command`. Empty lines, malformed command syntax, command numbers outside the unsigned range, and lines longer than 63 bytes excluding CR and LF produce no response. After an overflow, input resumes after the next LF.

## Reports

The [test progression decision](adr/Progression.md) explains why the command acknowledgement and the test result are separate.

Read the entire response before advancing. For example, from index zero on [Timer](index.md#what-each-procedure-verifies), send `G1` followed by LF. A completed measurement returns five lines.

```text
OK
T1 TimerPeriod
E1 periods >=2
R1 19
OK
```

The first `OK` acknowledges the command. `T<index> <name>` starts a test. Each `E<number> <name> <value>` declares an expectation. `EXPECTED(name, value)` returns its one-based index within this test. Names are single tokens. Values occupy the rest of the line.

A numeric expectation can end with an optional ` T<tolerance>` field. For example, `EXPECTED("gain", 1.0f, 0.0003f)` emits `E1 gain 1e0 T3e-4` at index one. The PC accepts values from 0.9997 through 1.0003 inclusive. The tolerance is an absolute distance in the same units as the value. Its sign is ignored. Omission means exact numeric equality.

Integer expectations accept signed or unsigned 32-bit tolerances without rounding. `EXPECTED("count", 10, 2)` emits `E1 count 10 T2` at index one and accepts 8 through 12. Use a float tolerance for fractional distances. Nonfinite tolerances return zero without allocating an index.

The public mantissa and exponent overloads have been removed. Update old calls such as `EXPECTED("value", 12, -3)` to `EXPECTED("value", 0.012f)` and `REPORT(idx, 12, -3)` to `REPORT(idx, 0.012f)`. The old expectation call now means 12 ± 3. The wire format still encodes floats with a mantissa and exponent.

`REPORT(index, value)` emits `R<number> <value>` for an already declared expectation. Reports can arrive in any order and consume no indices. Both APIs accept strings, signed and unsigned 32-bit integers, and floats. Nonfinite floats produce no line. A skipped expectation returns zero.

The final `OK` closes collection. The PC then requests outstanding values from the measurement provider and evaluates all observations together. Reject unknown, duplicate or zero report indices, incomplete replies and missing measurements. Discard observations at each test boundary. An `ERR <message>` indicates an execution error and leaves the index at the attempted step.

Wait for the closing response before sending another `G1`. Advancing early can interrupt an unfinished measurement. The next `G1` on Timer returns `OK` then `END` and restores index zero. `END` marks completion independently of earlier verdicts. To repeat the first test, send `G0` or `G3` followed by `G1`. Use `G2` to check progression after an uncertain reply. Repeating `G1` advances again.

## Arguments and values

The common commands require no arguments. Procedure commands may take up to 16 whitespace-separated tokens after the command number. An initial uppercase letter selects a parameter and must have a value in the same token. Other tokens have the zero character as their key. There is no quoting. A missing value or excess tokens discards the command.

`GetInt32`, `GetUint32`, `GetFloat` and `GetString` select the first matching key and use the caller's default for missing or invalid values. Strings point into the receive buffer. Copy any data needed beyond dispatch. Numeric arguments use decimal integers. Floats use a signed 32-bit integer mantissa with an optional `e` or `E` exponent from −38 to 38. For example, `5e-1` represents 0.5. Decimal points are rejected. The float reporting overload skips nonfinite values.

## Transport and timeouts

See the [transport decision](adr/Transport.md) for the boundary between the selected backend and the shared parser and transfer helpers.

`Io_WriteBlk` and `Io_ReadBlk` return the number of bytes transferred. `Io_ReadUntil` includes the delimiter in that count and leaves following bytes for the next read. It adds no string terminator. A short count can indicate a timeout. Check the last received byte to distinguish a delimiter from a partial line.

Each call uses elapsed [driver milliseconds](../fdlib/driver/Drv.md#millisecond-clock) and attempts I/O once even with a zero timeout. A timeout cannot interrupt a blocking backend call. Reporting allows 100 ms per write fragment and does not propagate a short count. A stalled transport can therefore leave an incomplete line. Use a client deadline and treat incomplete results as unknown.

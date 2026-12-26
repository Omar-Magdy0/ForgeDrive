# DvpBench

The DUT executes the procedure. DvpBench drives the [DVP ASCII exchange](../Dvp/Protocol.md), checks observations and writes JUnit XML. The [session](../../DvpBench/Session.h) works independently of the [desktop frontend](../../DvpBench/main.cpp). ForgeTool and DvpBench share the [host communication drivers](../../fdlib/host/comm/) and build separately.

## Build and run

Use a POSIX desktop with a C++23 compiler, CMake, Ninja, standalone Asio, Boost headers and libusb development files. From the repository root, start a [Host procedure](../Dvp/index.md#run-the-timer-procedure-on-host) or connect to a DUT.

```sh
python3 tools/fd.py DvpBench build
python3 tools/fd.py DvpBench test
python3 tools/fd.py DvpBench run
```

TCP defaults to loopback port 5001. Override with `--host` and `--port`. Select a USB device with `--transport usbxch --serial DEVICE_SERIAL`. Use the same mode flag for build and run. The runner stores `junit.xml`, `result.json` and diagnostics in `.fd/runs/<run-id>/`. Standalone execution defaults to `junit.xml` in the working directory.

```sh
./DvpBench/build/debug/DvpBench --xml results.xml
```

## Consumer interaction

Each run's `output.log` records the launch command and the exchange in order. Each line starts with its source (`DvpBench:`, `DUT:` or `stdin:`). These diagnostics go to stderr so stdout stays usable as a protocol stream.

Stdout streams DUT lines as they arrive. Stderr carries diagnostics. The bench sends G3 and advances with G1 after each complete exchange. For example, stdout may contain

```text
N1 Example
T1 Sensor
E1 count >=2
E2 gain 1e0 T3e-4
EEND 2
R1 4
REND 1
```

The bench checks each marker count against the lines received in that phase. A missing, malformed or mismatched count ends the session with an error. An empty test sends `EEND 0` and `REND 0`. When every observation arrives from the DUT, the bench advances automatically after `REND`.

After `REND`, supply only missing values on stdin, here `R2 10003e-4` followed by LF. Both sources use the same comparison. Numeric values use decimal arithmetic with inclusive absolute tolerances, bounds use inclusive comparison and other text matches exactly. Lines allow 64 ASCII bytes including LF and optional CR. The bench allows three seconds between complete lines. Send `G1` during an unfinished test to record an error and advance early. Send `G0` to abort and wait for `ABORTED`.

Exit 0 requires all checks and terminal END. Exit 1 indicates mismatches. Exit 2 indicates an incomplete session or execution error. JUnit records each announced test and preserves earlier results. A session error outside a test gets a separate error case. The procedure identifier from G3 names the suite and each test case’s class. A missing identifier stops the session before the first step.

A future ForgeTool subprocess can use these pipes and connect to a local TCP gateway using the same options.

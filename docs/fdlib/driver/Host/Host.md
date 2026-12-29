# Host driver backend

The [host generator](../../../../fdlib/driver/host/Gen/Gen.py) adds simulation headers to the [shared pipeline](../index.md#driver-specialization). Host registers no FDGEN directives. The shared generator writes device metadata to `device.cmake`. See [Dev.py](../../../../fdlib/driver/host/Gen/Dev.py) for host capabilities.

## Drv

[Drv.cpp](@${fdBase}$@/fdlib/driver/host/Drv.cpp) initializes [SilTick](@${fdBase}$@/fdlib/driver/host/SilTick.h) in INTERNAL mode by default. Tests that need manual stepping can initialize SilTick in EXTERNAL mode before driver startup. Advance this clock independently of any blocking delay. It sets `adcRefVlt` to 3.3 V and `adc2Vlt` to 3.3/4096 V per count.

[Critical sections](../Drv.md#critical-sections) share a function-local recursive mutex available before initialization. Entry can block behind another thread. Release on the owning thread. The returned token is constant and conveys no prior interrupt state.

FdDrv_Delay polls the shared counter. The [driver clock](../Drv.md#millisecond-clock) advances only on explicit increments. The optional [SysTick backend](@${fdBase}$@/fdlib/driver/host/Systick.cpp) schedules each interval using SilTick.RegisterEvent. Stopping invalidates queued events so an immediate restart cannot deliver an old callback. The callback runs under the recursive driver mutex. INTERNAL mode runs them on the existing worker. EXTERNAL mode runs them on the caller of AdvanceExt, so pausing simulation also pauses deadlines based on those events. The weak cycle-counter implementations return zero for both count and frequency. An override must establish a consistent counter and clock before using it for measurement.

## Timer

[Timer.cpp](@${fdBase}$@/fdlib/driver/host/Timer.cpp) schedules one event per enabled instance. The first deadline is `1000000000 / freq` whole nanoseconds after enabling. Repeating the same enable state has no effect. Frequency changes preserve the pending deadline. After OnPeriod returns, the timer uses the current rate for the next interval.

Timer operations and OnPeriod share the recursive driver mutex. Disable invalidates the current generation. A pending event can remain in the queue until its deadline, when it exits without calling OnPeriod or scheduling a successor. Re-enabling starts a fresh interval. A disable from another thread waits for an executing callback to finish. A callback can disable itself and finish normally. The driver skips rescheduling that generation even if the callback re-enables the timer.

Keep callbacks bounded and avoid waiting for another thread that needs the driver mutex. SilTick dispatches outside its queue lock. Internal mode uses its worker and external mode uses the caller of AdvanceExt. OnChannel has no host dispatch path. See the [Timer contract](../Timer.md).

## Usbxch

[Usbxch.cpp](@${fdBase}$@/fdlib/driver/host/Usbxch.cpp) registers the shared [SilServer](@${fdBase}$@/fdlib/driver/host/SilServer.h) TCP port 5001. The atomic connection flag publishes the first accepted socket. It does not serialize replacement by a second peer or detect disconnection. Registration failure is logged. Accepted sockets use nonblocking mode. Write uses `write_some` and can accept a prefix or return zero when the peer is stalled. The caller retains the unsent suffix for retry. WriteAvailable returns UINT32_MAX regardless of socket capacity. Flush returns zero.

Update, ReadAvailable, ReadReserve and nonempty copying reads pull available TCP bytes into the configured RX ring. The ring holds up to `rxBufSz - 1` bytes. Excess input stays queued in TCP. ReadAvailable reports ring occupancy after polling. Reservations split at wraparound and partial commits retain the unread suffix. Clear discards the ring and drains the socket backlog observed at entry. It returns zero and leaves transmission alone.

## MC3P provider boundary

Each consumer owns its host MC3P implementation. The [generated MC3P API](../Mc3p.md) stays the same as on embedded targets. The consumer supplies the referenced instance handle, backend hooks, measurements and output operations. It chooses the motor model, fidelity, time stepping and any co-simulation interface. See [the host MC3P decision](../adr/HostMc3p.md).

Check linkage and test the provider's model of current polarity, callback order, calibration and background scans independently. Do not infer physical peripheral behavior from host results.
